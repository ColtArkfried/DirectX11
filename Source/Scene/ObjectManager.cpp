#include "../Utility.h"
#include "../Device.h"
#include "../Scene.h"
#include "../Display.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <unordered_set>
#include <assimp/Importer.hpp>   // メインの読み込みクラス
#include <assimp/scene.h>        // 読み込んだデータ構造 (aiScene, aiMesh など)
#include <assimp/postprocess.h>  // 読み込み時のフラグ (aiProcess_...)

// -------------------------------------------------------------------
// スタティックメンバー(オブジェクト管理)
// -------------------------------------------------------------------
namespace
{
    LightBuffer lightBuffer;
    ShadowMap shadowMap;
    ShadowMap nearShadowMap;
    ShadowMap flashlightMap;
    DepthMap cameraDepth;
    EffectSystem effects;
    EffectRenderer effectRenderer;
}

std::vector<BaseObject*>                       ObjectManager::mAllObjects;
std::vector<Camera*>                           ObjectManager::mCameras;
std::vector<Light*>                            ObjectManager::mLights;
std::vector<Skybox*>                           ObjectManager::mSkyboxes;
std::vector<Model*>                            ObjectManager::mModels;
std::unordered_map<size_t, std::vector<void*>> ObjectManager::mPools;

std::unordered_map<WString, std::unordered_map<size_t, std::shared_ptr<std::vector<MESH_RESOURCE>>>> ObjectManager::mMeshes;
std::unordered_map<WString, std::shared_ptr<const MATERIAL>>         ObjectManager::mMaterials;
std::unordered_map<WString, std::vector<WString>>                    ObjectManager::mModelMaterialKeys;

// -------------------------------------------------------------------
// モデルの登録
// -------------------------------------------------------------------
void ObjectManager::registerObject(Model* model)
{
    mModels.push_back(model);
    effects.track(model);
}

// -------------------------------------------------------------------
// レーザーの移動範囲の設定
// -------------------------------------------------------------------
void ObjectManager::setLaserHalfExtents(std::optional<XMFLOAT3> limits)
{
    effects.setLaserHalfExtents(limits);
}

// -------------------------------------------------------------------
// レーザーの発射
// -------------------------------------------------------------------
bool ObjectManager::launchLaser(FXMVECTOR origin, FXMVECTOR forward, LaserSide side)
{
    return effects.launchLaser(origin, forward, side);
}

// -------------------------------------------------------------------
// 指定位置にエフェクトを発生
// -------------------------------------------------------------------
void ObjectManager::emitEffect(EffectEvent event, const XMFLOAT3& position)
{
    effects.emit(event, position);
}

// -------------------------------------------------------------------
// 更新
// ※ update() の中で createObject / createModel されても安全なように、
//   イテレータではなく添字でループする(新しいものは同フレームから更新される)
// -------------------------------------------------------------------
void ObjectManager::updateAll(void)
{
    // 1. カメラの処理
    for(size_t i = 0; i < mCameras.size(); ++i)
    {
        Camera* camera = mCameras[i];
        if(camera->getProcessFlag() && !camera->getDeleteFlag())
        {
            camera->update();
        }
    }

    // 2. ライトの処理
    for(size_t i = 0; i < mLights.size(); ++i)
    {
        Light* light = mLights[i];
        if(light->getProcessFlag() && !light->getDeleteFlag())
        {
            light->update();
        }
    }

    // 3. 天球の処理
    for(size_t i = 0; i < mSkyboxes.size(); ++i)
    {
        Skybox* skybox = mSkyboxes[i];
        if(skybox->getProcessFlag() && !skybox->getDeleteFlag())
        {
            skybox->update();
        }
    }

    // 4. 3Dモデルの移動や回転などの処理
    for(size_t i = 0; i < mModels.size(); ++i)
    {
        Model* model = mModels[i];
        if(model->getProcessFlag() && !model->getDeleteFlag())
        {
            model->update();
        }
    }

    // 移動後の位置でイベントを処理し、削除対象を描画前に回収する
    effects.update(Display::FrameController::getDeltaTime());
    removeGarbage();

    // 5. 3Dモデルの並べ替え (アルファブレンドを考慮したZソート)
    // ※半透明オブジェクトを描画する場合は、カメラから遠い順(奥から手前)にソートする必要があります。
    if(!mModels.empty() && !mCameras.empty())
    {
        // メインカメラの座標を取得 (mCameras[0]をメインカメラと仮定)
        const XMFLOAT3 cameraPos = mCameras[0]->getPosition();

        // カメラからの距離の二乗(sqrtを省いて高速化)
        auto distanceSq = [&cameraPos](const BaseObject* obj)
        {
            const XMFLOAT3 p = obj->getPosition();
            const float dx   = p.x - cameraPos.x;
            const float dy   = p.y - cameraPos.y;
            const float dz   = p.z - cameraPos.z;
            return dx * dx + dy * dy + dz * dz;
        };

        // 遠い順(降順)にソート
        std::sort(mModels.begin(), mModels.end(), [&distanceSq](const Model* a, const Model* b) {
            return distanceSq(a) > distanceSq(b);
        });
    }
}

// -------------------------------------------------------------------
// 描画
// -------------------------------------------------------------------
uint64_t ObjectManager::drawAll(const Ark::Display::ScreenReflections* reflections)
{
    RenderContext mainContext           = {};
    ComPtr<ID3D11DeviceContext> context = DirectXManager::getContext();

    if(context == nullptr)
    {
        return mainContext.triangles;
    }

    const Camera* camera = getMainCamera();
    if(!camera) return mainContext.triangles;

    // 描画ループに入る前に、RenderContextを組み立てる
    mainContext.pContext         = context.Get();
    mainContext.viewMatrix       = camera->getViewMatrix();       // メインカメラのView行列
    mainContext.projectionMatrix = camera->getProjectionMatrix(); // メインカメラのProj行列

    // 霧があるときは無限遠を背景色で表現する
    if(camera->getSettings().fogDensity == 0.0f)
    {
        mainContext.skyColor = camera->getSettings().skyColor();
        for(Skybox* skybox : mSkyboxes)
        {
            if(skybox->getProcessFlag() && !skybox->getDeleteFlag()) skybox->draw(mainContext);
        }
    }

    // 天球には照明を適用せず、モデルの描画前に一度だけ光源を設定する
    LightBuffer::ShadowLight shadow;

    if(mModels.empty())
    {
        effectRenderer.draw(mainContext, effects.getParticles());
        return mainContext.triangles;
    }

    D3D11_VIEWPORT viewport = {};
    UINT count              = 1;
    context->RSGetViewports(&count, &viewport);
    if(!count || viewport.Width < 1 || viewport.Height < 1) return mainContext.triangles;

    // メイン画面と同じ画角で環境遮蔽用の深度を生成する
    const bool useAO = cameraDepth.render(mainContext, mModels,
        static_cast<UINT>(viewport.Width), static_cast<UINT>(viewport.Height), 6);
    if(!lightBuffer.bind(context.Get(), mLights, *camera, shadow, useAO, effects.getFlashes())) return mainContext.triangles;

    // シャドウマップの描画(広域、近距離、懐中電灯)
    shadowMap.render(context.Get(), mModels, *camera, shadow, ShadowMap::Range::Wide);
    nearShadowMap.render(context.Get(), mModels, *camera, shadow, ShadowMap::Range::Near);
    flashlightMap.renderFlashlight(context.Get(), mModels, *camera);

    // 霧で背景を隠す場合も環境光は維持する
    ID3D11ShaderResourceView* emptyEnvironment[2] = {};
    context->PSSetShaderResources(7, 2, emptyEnvironment);

    for(Skybox* skybox : mSkyboxes)
    {
        if(skybox->getProcessFlag() && !skybox->getDeleteFlag()) skybox->bindEnvironment(context.Get());
    }

    if(reflections) reflections->begin(context.Get());

    // ソート済みの3Dモデルを描画
    for(size_t i = 0; i < mModels.size(); ++i)
    {
        Model* model = mModels[i];
        if(model->getProcessFlag() && !model->getDeleteFlag())
        {
            model->draw(mainContext);
        }
    }

    // エフェクトが反射用の出力に混ざらないようにする
    if(reflections) reflections->end(context.Get());
    effectRenderer.draw(mainContext, effects.getParticles());
    return mainContext.triangles;
}

// -------------------------------------------------------------------
// 破棄
// -------------------------------------------------------------------

// -------------------------------------------------------------------
// cleanup → デストラクタ → プールへ返却(メモリ領域自体は OS に返却しない)
// -------------------------------------------------------------------
void ObjectManager::recycle(BaseObject* obj)
{
    // 終了処理を実行(リソースの参照もここで手放させる)
    obj->cleanup();

    // 実行時型情報(RTTI)を利用して、実際の派生クラスの型ハッシュを取得
    const size_t typeHash = typeid(*obj).hash_code();

    // デストラクタを明示的に呼び出す
    obj->~BaseObject();

    // 空きメモリとしてプールにストックする
    mPools[typeHash].push_back(obj);
}

// -------------------------------------------------------------------
// 削除フラグの付いたオブジェクトの破棄
// -------------------------------------------------------------------
void ObjectManager::removeGarbage(void)
{
    // 各カテゴリ配列から除外(この時点ではポインタの整理のみ)
    swapAndPopGarbage(mCameras);
    swapAndPopGarbage(mLights);
    swapAndPopGarbage(mSkyboxes);

    for(Model* model : mModels)
    {
        if(model->getDeleteFlag()) effects.forget(model);
    }

    swapAndPopGarbage(mModels);

    // マスター配列からの Swap and Pop と、プールへのメモリ返却
    bool removed = false;

    for(size_t i = 0; i < mAllObjects.size(); )
    {
        BaseObject* obj = mAllObjects[i];
        if(obj->getDeleteFlag())
        {
            recycle(obj);

            mAllObjects[i] = mAllObjects.back();
            mAllObjects.pop_back();
            removed = true;
        }
        else
        {
            ++i;
        }
    }

    // オブジェクトが手放したリソースを解放する(recycle の後に呼ぶこと)
    // ※同じモデルを頻繁に作り直す場合は、ここから外してシーン切り替え時だけ呼ぶ運用にする
    if(removed)
    {
        releaseUnusedResources();
    }
}

// -------------------------------------------------------------------
// 全オブジェクトの終了処理
// -------------------------------------------------------------------
void ObjectManager::cleanupAll(void)
{
    // シーン終了時には破棄演出を発生させない
    effects        = {};
    effectRenderer = {};

    // 1. 現在アクティブなオブジェクトの終了処理と完全解放
    for(auto* obj : mAllObjects)
    {
        obj->cleanup();
        obj->~BaseObject();       // デストラクタ呼び出し
        ::operator delete(obj);   // メモリ領域を完全にOSへ返却
    }

    mAllObjects.clear();
    mCameras.clear();
    mLights.clear();
    cameraDepth   = {};
    flashlightMap = {};
    shadowMap     = {};
    nearShadowMap = {};
    lightBuffer.cleanup();
    mSkyboxes.clear();
    mModels.clear();

    // 2. プールで待機中の未使用メモリも完全解放
    for(auto& pair : mPools)
    {
        for(void* ptr : pair.second)
        {
            ::operator delete(ptr);
        }
    }

    mPools.clear();

    // 3. オブジェクトが全部消えた後で、リソースを全て破棄
    releaseAllResources();
}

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

            const WString key  = Utility::toDebugText(prop->mKey.C_Str());
            const WString path = Utility::toDebugText(str.C_Str());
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
bool ObjectManager::importModel(const WString& modelName, bool needsTangents, IMPORTED_MODEL& out)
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
void ObjectManager::commitMaterials(const WString& key, const IMPORTED_MODEL& imported)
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
void ObjectManager::unregisterMaterials(const WString& modelKey)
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
std::shared_ptr<const MATERIAL> ObjectManager::getMaterial(const WString& materialKey)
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
bool ObjectManager::setMaterial(const WString& modelKey, size_t meshIndex, const WString& materialKey)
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
void ObjectManager::releaseUnusedResources(void)
{
    // 1. メッシュ(ObjectManager だけが保持している = どのオブジェクトも使っていない)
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
void ObjectManager::releaseAllResources(void)
{
    mMeshes.clear();
    mMaterials.clear();
    mModelMaterialKeys.clear();
    ResourceCache::cleanup();
}
