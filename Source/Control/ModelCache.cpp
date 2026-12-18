#include "../Utility.h"
#include "../Device.h"
#include "../Scene.h"
#include "../Control.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <unordered_set>
#include <assimp/Importer.hpp>   // メインの読み込みクラス
#include <assimp/scene.h>        // 読み込んだデータ構造 (aiScene, aiMesh など)
#include <assimp/postprocess.h>  // 読み込み時のフラグ (aiProcess_...)

std::unordered_map<WString, std::unordered_map<std::type_index, std::shared_ptr<std::vector<MESH_RESOURCE>>>> ModelCache::mMeshes;
std::unordered_map<WString, std::shared_ptr<const MATERIAL>>         ModelCache::mMaterials;
std::unordered_map<WString, std::vector<WString>>                    ModelCache::mModelMaterialKeys;

// -------------------------------------------------------------------
// 内部で使うヘルパー(Assimp の型はこのファイルの中だけで使う)
// -------------------------------------------------------------------
namespace
{
    // -------------------------------------------------------------------
    // UTF-8 の文字列を WString に変換する
    // -------------------------------------------------------------------
    WString utf8ToWide(const std::string& s)
    {
        return std::filesystem::path(
            std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size())).wstring();
    }

    // モデルごとのテクスチャ設定と、基本色が未指定の場合の対応表
    struct MaterialSettings
    {
        UINT maxTextureSize = 0; // 0 はデバイスの既定上限
        std::unordered_map<WString, WString> diffuse;
        TexturePtr maskMap;
        float importYaw = 0.0f; // FBX の正面を +Z に合わせる水平角（度）
        std::unordered_set<std::string> excludeMeshNodes; // 当たり判定用や遠景用のメッシュを除外する
    };

    // -------------------------------------------------------------------
    // マテリアル設定の読み込み
    // -------------------------------------------------------------------
    MaterialSettings readMaterialSettings(std::filesystem::path modelPath)
    {
        modelPath.replace_extension(L".materials.json");
        std::ifstream file(modelPath);
        if(!file) return {};

        MaterialSettings settings;
        const auto root = nlohmann::json::parse(file, nullptr, false);

        if(!root.is_object())
        {
            DUMP(L"テクスチャ対応表が不正です: %ls", modelPath.c_str());
            return {};
        }

        auto yaw = root.find("importYaw");
        if(yaw != root.end() && yaw->is_number() && std::isfinite(yaw->get<float>()))
        {
            settings.importYaw = std::remainder(yaw->get<float>(), 360.0f);
        }

        auto excluded = root.find("excludeMeshNodes");
        if(excluded != root.end() && excluded->is_array())
        {
            for(const auto& name : *excluded)
            {
                if(name.is_string()) settings.excludeMeshNodes.insert(name.get<std::string>());
            }
        }

        auto limit = root.find("maxTextureSize");
        if(limit != root.end() && limit->is_number_unsigned() && *limit <= D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION)
        {
            settings.maxTextureSize = limit->get<UINT>();
        }

        // matched は名前や画像から推定した対応、substitutes は代替素材
        for(const char* group : {"matched", "substitutes"})
        {
            auto entries = root.find(group);
            if(entries == root.end() || !entries->is_object()) continue;

            for(auto it = entries->begin(); it != entries->end(); ++it)
            {
                if(!it->is_string()) continue;

                const std::filesystem::path name = utf8ToWide(it->get<std::string>());
                if(name.empty() || name.has_parent_path() || !name.has_extension()) continue;

                settings.diffuse.emplace(utf8ToWide(it.key()), name.wstring());
            }
        }

        // 全パーツで共有する補助画像は色変換をせず、モデルごとに一度だけ取得する
        const auto mask = root.find("maskMap");

        if(mask != root.end() && mask->is_string())
        {
            const std::filesystem::path name = utf8ToWide(mask->get<std::string>());
            if(!name.has_parent_path() && name.has_extension())
            {
                const auto path = modelPath.parent_path().parent_path() / L"texture" / name;
                settings.maskMap = ResourceCache::acquireTexture(path.wstring(), settings.maxTextureSize, false);
                if(!settings.maskMap) DUMP(L"マスク画像を読み込めません: %ls", path.c_str());
            }
        }

        return settings;
    }

    // -------------------------------------------------------------------
    // テクスチャを1枚読み込む(types は先に書いたタイプを優先して探す)
    // 見つからなければ false。ファイルは見つかったのに読み込めなかった時は failed を立てる
    // -------------------------------------------------------------------
    bool loadTexture(const aiScene* scene, const aiMaterial* mat,
                     std::initializer_list<aiTextureType> types, UINT index,
                     const std::filesystem::path& modelPath, const std::filesystem::path& assetRoot,
                     TexturePtr& out, UINT maxSize, bool& failed)
    {
        for(aiTextureType type : types)
        {
            aiString raw;
            if(mat->GetTexture(type, index, &raw) != AI_SUCCESS) continue;

            // 埋め込みテクスチャ("*0" など)はファイルではないので別扱い
            if(scene->GetEmbeddedTexture(raw.C_Str()) != nullptr)
            {
                DUMP(L"埋め込みテクスチャは未対応です");
                continue;
            }

            WString texPath = Utility::TexturePathResolver::resolve(modelPath, assetRoot, raw.C_Str());
            if(texPath.empty())
            {
                DUMP(L"FBXの参照先が見つかりません: %ls", utf8ToWide(raw.C_Str()).c_str());
                continue;
            }

            out = ResourceCache::acquireTexture(texPath, maxSize,
                type == aiTextureType_DIFFUSE || type == aiTextureType_BASE_COLOR);

            if(out == nullptr)
            {
                DUMP(L"テクスチャのファイルは見つかりましたが、読み込みに失敗しました");
                failed = true;
                return false;
            }

            return true;
        }

        return false;
    }

    // -------------------------------------------------------------------
    // aiMaterial からマテリアルを作る(mat が nullptr なら、テクスチャ無しのマテリアル)
    // -------------------------------------------------------------------
    std::shared_ptr<MATERIAL> buildMaterial(const aiScene* scene, const aiMaterial* mat, const WString& name,
                                            const std::filesystem::path& modelPath, const std::filesystem::path& assetRoot,
                                            const WString& modelName, const MaterialSettings& settings, bool& failed)
    {
        auto material = std::make_shared<MATERIAL>();
        material->name = name;

        if(mat != nullptr)
        {
            loadTexture(scene, mat, {aiTextureType_DIFFUSE, aiTextureType_BASE_COLOR}, 0, modelPath, assetRoot, material->pTextures[TEX_DIFFUSE], settings.maxTextureSize, failed);
            loadTexture(scene, mat, {aiTextureType_DIFFUSE}, 1, modelPath, assetRoot, material->pTextures[TEX_DIFFUSE2], settings.maxTextureSize, failed);
            loadTexture(scene, mat, {aiTextureType_NORMALS, aiTextureType_HEIGHT}, 0, modelPath, assetRoot, material->pTextures[TEX_NORMAL], settings.maxTextureSize, failed);
            loadTexture(scene, mat, {aiTextureType_SPECULAR}, 0, modelPath, assetRoot, material->pTextures[TEX_SPECULAR], settings.maxTextureSize, failed);
        }

        material->maskMap = settings.maskMap;

        // FBXの参照を優先し、未解決のときだけ対応表、モデルと同名の画像の順で探す
        if(!material->pTextures[TEX_DIFFUSE])
        {
            WString texPath;
            auto entry = settings.diffuse.find(name);

            if(entry != settings.diffuse.end())
            {
                const auto path = assetRoot / L"texture" / entry->second;
                std::error_code ec;

                if(std::filesystem::is_regular_file(path, ec))
                {
                    texPath = path.lexically_normal().wstring();
                }
                else
                {
                    DUMP(L"対応表の画像が見つかりません: %ls", path.c_str());
                }
            }

            if(texPath.empty())
            {
                texPath = Utility::TexturePathResolver::findByStem(assetRoot, modelName);
            }

            if(!texPath.empty())
            {
                material->pTextures[TEX_DIFFUSE] = ResourceCache::acquireTexture(texPath, settings.maxTextureSize);
                if(material->pTextures[TEX_DIFFUSE] == nullptr)
                {
                    DUMP(L"テクスチャのファイルは見つかりましたが、読み込みに失敗しました");
                    failed = true;
                }
            }
            else
            {
                DUMP(L"基本色の画像が見つかりません: %ls:%ls", modelName.c_str(), name.c_str());
            }
        }

        return material;
    }

#ifdef _DEBUG
    // -------------------------------------------------------------------
    // マテリアルの文字列プロパティを出力ウィンドウに出す(テクスチャ参照の確認用)
    // -------------------------------------------------------------------
    void dumpMaterial(const aiMaterial* material)
    {
        DUMP(L"\n=== MATERIAL DEBUG START ===");
        for(unsigned int p = 0; p < material->mNumProperties; ++p)
        {
            const aiMaterialProperty* prop = material->mProperties[p];
            if(prop->mType != aiPTI_String) continue;

            aiString str;
            material->Get(prop->mKey.C_Str(), prop->mSemantic, prop->mIndex, str);

            const WString key  = utf8ToWide(prop->mKey.C_Str());
            const WString path = utf8ToWide(str.C_Str());
            DUMP(L"[MatProp] Key: %ls | Semantic(TextureType): %u | Path: %ls",
                key.c_str(), prop->mSemantic, path.c_str());
        }

        DUMP(L"=== MATERIAL DEBUG END ===");
    }
#endif

    // -------------------------------------------------------------------
    // use_count() == 1(キャッシュだけが保持している)の要素を取り除く
    // -------------------------------------------------------------------
    template<typename Map>
    void eraseUnused(Map& m)
    {
        for(auto it = m.begin(); it != m.end(); )
        {
            if(it->second.use_count() == 1) it = m.erase(it);
            else                            ++it;
        }
    }
}

// -------------------------------------------------------------------
// ファイルの読み込み
// -------------------------------------------------------------------
bool ModelCache::importModel(const WString& modelName, bool needsTangents, IMPORTED_MODEL& out)
{
    // --- アセット規約(この規約は、ここ(モデルの読み込み)の中だけで有効) ---
    //   キー "ground"         → Data/Assets/ground/model/ground.fbx
    //   キー "ground/broken"  → Data/Assets/ground/model/broken.fbx
    //   同じアセットにFBXが複数ある場合は "アセット名/モデル名" で指定する

    // アセットのルート(例: Data/Assets/ground)。テクスチャ探索の起点にもなる
    const size_t slash      = modelName.find(L'/');
    const WString assetName = (slash == WString::npos) ? modelName : modelName.substr(0, slash);

    const std::filesystem::path assetRoot = std::filesystem::path(L"Data\\Assets") / assetName;
    const std::filesystem::path modelPath = assetRoot / L"model" / (modelName + L".fbx");

    std::error_code ec;
    if(!std::filesystem::exists(modelPath, ec))
    {
        DEBUGBREAK(L"エラー:3Dモデルのファイルが見つかりません");
        return false;
    }

    // Assimpには UTF-8 のパスを渡す
    const std::u8string u8Path = modelPath.generic_u8string();
    const std::string tempPath(reinterpret_cast<const char*>(u8Path.data()), u8Path.size());

    Assimp::Importer importer;

    // 1. Assimpでファイルを読み込む
    const aiScene* scene = importer.ReadFile(
        tempPath,
        aiProcess_Triangulate |           // ポリゴンをすべて三角形に分割
        aiProcess_ConvertToLeftHanded |   // DirectX用の左手系座標に変換
        aiProcess_GenNormals |            // 法線がなければ自動生成
        (needsTangents ? aiProcess_CalcTangentSpace : 0u)
    );

    if(!scene || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) || !scene->mRootNode)
    {
        DUMP(L"モデル: %ls (%ls)", modelPath.c_str(), utf8ToWide(importer.GetErrorString()).c_str());
        DEBUGBREAK(L"エラー:3Dモデルの読み込みに失敗しました");
        return false;
    }

    // 2. シーンに含まれるマテリアルを、1つずつ作る(メッシュごとではなくマテリアルごとに1回だけ)
    //    マテリアルが1つも無いモデルには、テクスチャ無しのマテリアルを1つ用意する
    const auto settings = readMaterialSettings(modelPath);
    bool texFailed      = false;
    std::unordered_set<WString> usedNames;
    const unsigned int materialCount = (scene->mNumMaterials > 0) ? scene->mNumMaterials : 1u;

    for(unsigned int i = 0; i < materialCount; ++i)
    {
        const aiMaterial* mat = (i < scene->mNumMaterials) ? scene->mMaterials[i] : nullptr;

        // マテリアル名(空や重複は番号で区別する)
        WString name;

        if(mat != nullptr)
        {
            aiString matName;
            if(mat->Get(AI_MATKEY_NAME, matName) == AI_SUCCESS)
            {
                name = utf8ToWide(matName.C_Str());
            }
        }

        if(name.empty())
        {
            name = L"material" + std::to_wstring(i);
        }

        // 同じモデル内で重複するマテリアル名を区別する
        if(!usedNames.insert(name).second)
        {
            name += L"#" + std::to_wstring(i);
        }

        const WString materialKey = modelName + L":" + name;
        out.materialKeys.push_back(materialKey);

        // すでに登録されていれば、それを使う(別の頂点の型で読み込み直す場合など)
        auto registered = mMaterials.find(materialKey);

        if(registered != mMaterials.end())
        {
            out.materials.push_back(registered->second);
            continue;
        }

    #ifdef _DEBUG
        if(mat != nullptr) dumpMaterial(mat);
    #endif

        out.materials.push_back(
            buildMaterial(scene, mat, name, modelPath, assetRoot, modelName, settings, texFailed));
    }

    if(texFailed)
    {
        DEBUGBREAK(L"テクスチャの読み込みに失敗しました");
        return false;
    }

    // 3. ノードを辿って、各ノードが参照するメッシュ(パーツ)を、ワールド変換を反映して取り出す
    //    パーツごとに分かれたFBXでは、位置・回転・拡大はノード側が持ち、メッシュの頂点は各パーツのローカル座標になっている。
    //    ノードの変換を頂点に反映しないと、全パーツが原点に重なってしまう。
    auto extractMesh = [&](const aiMesh* src, const aiMatrix4x4& global)
    {
        if(src->mNumVertices == 0 || src->mNumFaces == 0)
        {
            DUMP(L"頂点または面が無いパーツがあるので、読み飛ばします");
            return;
        }

        // 位置はワールド変換、法線は逆転置行列、接線は回転・拡大の部分(3x3)で変換する
        const aiMatrix3x3 rot(global);
        const float det = rot.Determinant();

        // 非一様スケールを含む変換でも法線が面に垂直になるようにする
        aiMatrix3x3 normalMat;   // 単位行列
        if(std::fabs(det) > 1e-12f)
        {
            normalMat = rot;
            normalMat.Inverse().Transpose();
        }

        IMPORTED_MESH mesh;
        mesh.materialIndex = (src->mMaterialIndex < out.materials.size()) ? src->mMaterialIndex : 0;

        // --- 頂点データの抽出 ---
        mesh.positions.reserve(src->mNumVertices);
        mesh.normals.reserve(src->mNumVertices);
        mesh.uvs.reserve(src->mNumVertices);
        mesh.indices.reserve(static_cast<size_t>(src->mNumFaces) * 3);

        if(needsTangents)
        {
            mesh.tangents.reserve(src->mNumVertices);
        }

        for(unsigned int v = 0; v < src->mNumVertices; ++v)
        {
            // 位置
            const aiVector3D p = global * src->mVertices[v];
            mesh.positions.push_back({p.x, p.y, p.z});

            // 法線
            if(src->HasNormals()) {
                aiVector3D n = normalMat * src->mNormals[v];
                n.NormalizeSafe();
                mesh.normals.push_back({n.x, n.y, n.z});
            }
            else {
                mesh.normals.push_back({0.0f, 1.0f, 0.0f});
            }

            // UV座標 (0番目)
            if(src->mTextureCoords[0]) {
                mesh.uvs.push_back({src->mTextureCoords[0][v].x, src->mTextureCoords[0][v].y});
            }
            else {
                mesh.uvs.push_back({0.0f, 0.0f});
            }

            if(!needsTangents)
            {
                continue;
            }

            // タンジェント
            if(src->HasTangentsAndBitangents()) {
                aiVector3D t = rot * src->mTangents[v];
                t.NormalizeSafe();
                mesh.tangents.push_back({t.x, t.y, t.z});
            }
            else {
                mesh.tangents.push_back({1.0f, 0.0f, 0.0f});
            }
        }

        // --- インデックスデータの抽出 ---
        // 三角形だけを取り出す(点や線のパーツが混ざっていても、描画を壊さない)
        // ミラー(拡大が負)のパーツは、面の向きが裏返るので、巻き順を入れ替えて揃える
        for(unsigned int f = 0; f < src->mNumFaces; ++f)
        {
            const aiFace& face = src->mFaces[f];
            if(face.mNumIndices != 3) continue;

            mesh.indices.push_back(face.mIndices[0]);
            mesh.indices.push_back(det < 0.0f ? face.mIndices[2] : face.mIndices[1]);
            mesh.indices.push_back(det < 0.0f ? face.mIndices[1] : face.mIndices[2]);
        }

        if(mesh.indices.empty())
        {
            DUMP(L"三角形の面が無いパーツがあるので、読み飛ばします");
            return;
        }

        out.meshes.push_back(std::move(mesh));
    };

    struct NODE_ITEM
    {
        const aiNode* node;
        aiMatrix4x4   parent;   // 親までのワールド変換
    };

    std::vector<NODE_ITEM> stack;

    // 頂点・法線・接線とメッシュ境界に同じ補正がかかるようルートの親で回転する
    aiMatrix4x4 orientation;
    aiMatrix4x4::RotationY(XMConvertToRadians(settings.importYaw), orientation);
    stack.push_back({scene->mRootNode, orientation});

    // 親の変換行列を引き継いで子ノードを処理
    while(!stack.empty())
    {
        const NODE_ITEM item = stack.back();
        stack.pop_back();

        const aiMatrix4x4 global = item.parent * item.node->mTransformation;

        // 同じメッシュを複数のノードが参照していれば、そのぶん取り出す
        if(settings.excludeMeshNodes.empty() || !settings.excludeMeshNodes.contains(item.node->mName.C_Str()))
        {
            for(unsigned int m = 0; m < item.node->mNumMeshes; ++m)
            {
                extractMesh(scene->mMeshes[item.node->mMeshes[m]], global);
            }
        }

        // 子ノード(元の並び順で処理されるよう、逆順に積む)
        for(unsigned int c = item.node->mNumChildren; c > 0; --c)
        {
            stack.push_back({item.node->mChildren[c - 1], global});
        }
    }

    if(out.meshes.empty())
    {
        DEBUGBREAK(L"エラー:描画できるメッシュ(三角形のパーツ)がありません");
        return false;
    }

    return true;
}

// -------------------------------------------------------------------
// マテリアルの登録・取得・差し替え
// -------------------------------------------------------------------
void ModelCache::commitMaterials(const WString& key, const IMPORTED_MODEL& imported)
{
    // すでに登録済み(別の頂点の型で読み込み済み)なら、何もしない
    if(mModelMaterialKeys.find(key) != mModelMaterialKeys.end()) return;

    for(size_t i = 0; i < imported.materials.size(); ++i)
    {
        // 同じキーが登録済みなら、上書きせずに先のものを残す
        const bool added = mMaterials.emplace(imported.materialKeys[i], imported.materials[i]).second;

    #ifdef _DEBUG
        if(added)
        {
            // 他のモデルから使う時のキーを確認できるように出力する
            DUMP(L"[Material] %ls", imported.materialKeys[i].c_str());
        }
    #endif
        (void) added;
    }

    mModelMaterialKeys[key] = imported.materialKeys;
}

// -------------------------------------------------------------------
// モデルに紐づくマテリアルの登録解除
// -------------------------------------------------------------------
void ModelCache::unregisterMaterials(const WString& modelKey)
{
    auto it = mModelMaterialKeys.find(modelKey);
    if(it == mModelMaterialKeys.end()) return;

    // 他のモデルが借りているマテリアルは shared_ptr で残る
    for(const WString& materialKey : it->second)
    {
        mMaterials.erase(materialKey);
    }

    mModelMaterialKeys.erase(it);
}

// -------------------------------------------------------------------
// マテリアルの取得
// -------------------------------------------------------------------
std::shared_ptr<const MATERIAL> ModelCache::getMaterial(const WString& materialKey)
{
    auto it = mMaterials.find(materialKey);
    if(it == mMaterials.end())
    {
        return nullptr;
    }

    return it->second;
}

// -------------------------------------------------------------------
// マテリアルの差し替え
// -------------------------------------------------------------------
bool ModelCache::setMaterial(const WString& modelKey, size_t meshIndex, const WString& materialKey)
{
    std::shared_ptr<const MATERIAL> material = getMaterial(materialKey);
    if(material == nullptr)
    {
        DEBUGBREAK(L"エラー:指定されたマテリアルが見つかりません(先にそのモデルを読み込んでください)");
        return false;
    }

    auto modelIt = mMeshes.find(modelKey);
    if(modelIt == mMeshes.end())
    {
        DEBUGBREAK(L"エラー:マテリアルを差し替えるモデルが読み込まれていません");
        return false;
    }

    // 先に全ての頂点の型で範囲を確認する(途中まで反映された状態で失敗させないため)
    for(auto& entry : modelIt->second)
    {
        if(meshIndex >= entry.second->size())
        {
            DEBUGBREAK(L"エラー:メッシュの番号が範囲外です");
            return false;
        }
    }

    // 頂点の型ごとに保持されているメッシュ全部に反映する
    for(auto& entry : modelIt->second)
    {
        (*entry.second)[meshIndex].pMaterial = material;
    }

    return true;
}

// -------------------------------------------------------------------
// リソースの解放
// -------------------------------------------------------------------
void ModelCache::releaseUnusedResources(void)
{
    // 1. メッシュ(ModelCache だけが保持している = どのオブジェクトも使っていない)
    for(auto modelIt = mMeshes.begin(); modelIt != mMeshes.end(); )
    {
        auto& formats = modelIt->second;
        eraseUnused(formats);

        if(formats.empty())
        {
            // 全ての頂点の型が消えたら、マテリアルの登録も外す
            unregisterMaterials(modelIt->first);
            modelIt = mMeshes.erase(modelIt);
        }
        else
        {
            ++modelIt;
        }
    }

    // 2. メッシュとマテリアルが手放したテクスチャ・シェーダーを解放する
    //    ※必ずメッシュの後。先に呼ぶと、まだ参照されているように見えて残る
    ResourceCache::releaseUnused();
}

// -------------------------------------------------------------------
// 共有リソースの一括解放
// -------------------------------------------------------------------
void ModelCache::releaseAllResources(void)
{
    mMeshes.clear();
    mMaterials.clear();
    mModelMaterialKeys.clear();
    ResourceCache::cleanup();
}

// -------------------------------------------------------------------
// ファイルから読み込むモデルと同じバッファ生成・キャッシュ処理に渡す
// -------------------------------------------------------------------
bool ModelCache::buildPrimitive(const WString& key, IMPORTED_MODEL& out)
{
    auto& mesh = out.meshes.emplace_back();

    // 面の中心と二つの辺方向から、法線を共有しない四頂点を作る
    auto face = [&](XMVECTOR center, XMVECTOR right, XMVECTOR down, bool floor)
    {
        const auto base = static_cast<uint32_t>(mesh.positions.size());
        XMFLOAT3 normal;
        XMStoreFloat3(&normal, XMVector3Cross(right, down));

        for(int i = 0; i < 4; ++i)
        {
            float u = static_cast<float>(i % 2);
            float v = static_cast<float>(i / 2);
            XMFLOAT3 position;
            XMStoreFloat3(&position, center + right * (u - 0.5f) + down * (v - 0.5f));
            mesh.positions.push_back(position);
            mesh.normals.push_back(normal);

            // 床は負の UV で識別し、シェーダー側でワールド座標から目盛りを作る
            mesh.uvs.emplace_back(floor ? -1.0f : u, v);
        }

        mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base + 2, base + 1, base + 3});
    };

    const XMVECTOR x = g_XMIdentityR0;
    const XMVECTOR y = g_XMIdentityR1;
    const XMVECTOR z = g_XMIdentityR2;

    if(key == L"floor")
    {
        face(XMVectorZero(), x, -z, true);
    }

    else if(key == L"cube")
    {
        face(-z * 0.5f, x, -y, false);
        face(z * 0.5f, -x, -y, false);
        face(x * 0.5f, z, -y, false);
        face(-x * 0.5f, -z, -y, false);
        face(y * 0.5f, x, -z, false);
        face(-y * 0.5f, x, z, false);
    }

    else if(key == L"sphere")
    {
        // 経度の継ぎ目は頂点を分け、極では面積ゼロの三角形を作らない
        constexpr uint32_t SLICES = 96;
        constexpr uint32_t STACKS = 48;

        // 球の頂点データ作成
        for(uint32_t row = 0; row <= STACKS; ++row)
        {
            const float v = static_cast<float>(row) / STACKS;

            // 分割位置から直接四捨五入し、丸め誤差の累積を避ける
            const auto latitude = Utility::sinCosDegrees((row * 180 + STACKS / 2) / STACKS);

            for(uint32_t col = 0; col <= SLICES; ++col)
            {
                const float u        = static_cast<float>(col) / SLICES;
                const auto longitude = Utility::sinCosDegrees((col * 360 + SLICES / 2) / SLICES);
                XMFLOAT3 n(latitude.sine * longitude.cosine, latitude.cosine, latitude.sine * longitude.sine);
                mesh.positions.emplace_back(n.x * 0.5f, n.y * 0.5f, n.z * 0.5f);
                mesh.normals.push_back(n);
                mesh.uvs.emplace_back(u * 12.0f, v * 6.0f);
                if(row == STACKS || col == SLICES) continue;

                const uint32_t a = row * (SLICES + 1) + col;
                const uint32_t b = a + SLICES + 1;
                if(row != 0) mesh.indices.insert(mesh.indices.end(), {a, a + 1, b});
                if(row + 1 != STACKS) mesh.indices.insert(mesh.indices.end(), {b, a + 1, b + 1});
            }
        }
    }
    else
    {
        DUMP(L"未対応の基本形状です: %ls", key.c_str());
        return false;
    }

    auto material = std::make_shared<MATERIAL>();
    material->name = L"white";
    out.materials.push_back(material);
    out.materialKeys.push_back(L"primitive:" + key + L":white");
    return true;
}
