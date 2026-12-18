#include "../Scene.h"
#include "../Control.h"
#include "../Utility.h"
#include "../Display.h"
#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

using Ark::Device::DirectXManager;

namespace
{
    struct Vertex
    {
        XMFLOAT3 position;
        XMFLOAT3 normal;
        XMFLOAT2 uv;
        XMFLOAT3 tangent;
        UINT indices[4]  = {};
        float weights[4] = {};
    };

    // -------------------------------------------------------------------
    // AssimpのベクトルをXMFLOAT3に変換
    // -------------------------------------------------------------------
    XMFLOAT3 vector3(const aiVector3D& v)
    {
        return {v.x, v.y, v.z};
    }

    // -------------------------------------------------------------------
    // AssimpのクォータニオンをXMFLOAT4に変換
    // -------------------------------------------------------------------
    XMFLOAT4 quaternion(const aiQuaternion& q)
    {
        return {q.x, q.y, q.z, q.w};
    }

    // -------------------------------------------------------------------
    // Assimpの列ベクトル用行列をDirectXMathの行ベクトル用に変換する
    // -------------------------------------------------------------------
    XMMATRIX toMatrix(const aiMatrix4x4& m)
    {
        return XMMATRIX(m.a1, m.b1, m.c1, m.d1, m.a2, m.b2, m.c2, m.d2,
                        m.a3, m.b3, m.c3, m.d3, m.a4, m.b4, m.c4, m.d4);
    }

    constexpr const char* ROOT = "Data/Assets/character/";
}

// -------------------------------------------------------------------
// キャラクターモデルとモーションの読み込み
// -------------------------------------------------------------------
bool SkinnedModel::loadCharacter(const WString& shaderPath)
{
    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFile(String(ROOT) + "model/Armature.fbx",
        aiProcess_Triangulate | aiProcess_ConvertToLeftHanded | aiProcess_CalcTangentSpace |
        aiProcess_LimitBoneWeights);
    if(!scene || !scene->mRootNode || !scene->HasMeshes() || !mConstantBuffer) return false;

    // 親を先に格納し、FBXの事前回転も階層の一部として保持する
    std::unordered_map<String, int> nodes;
    auto visit = [&](auto& self, const aiNode* node, int parent) -> void
    {
        const int index = static_cast<int>(mJoints.size());
        Joint joint     = {};
        joint.name   = node->mName.C_Str();
        joint.parent = parent;
        aiVector3D scale, position;
        aiQuaternion rotation;
        node->mTransformation.Decompose(scale, rotation, position);
        joint.bind        = {quaternion(rotation), vector3(position)};
        nodes[joint.name] = index;
        mJoints.push_back(joint);

        for(unsigned i = 0; i < node->mNumChildren; ++i) self(self, node->mChildren[i], index);
    };
    visit(visit, scene->mRootNode, -1);

    auto meshes = std::make_shared<std::vector<MESH_RESOURCE>>();
    for(unsigned i = 0; i < scene->mNumMeshes; ++i)
    {
        const aiMesh& src = *scene->mMeshes[i];
        if(!src.HasBones() || !src.HasNormals() || !src.HasTextureCoords(0) ||
           !src.HasTangentsAndBitangents() || !src.HasFaces()) return false;

        std::vector<Vertex> vertices(src.mNumVertices);
        for(unsigned j = 0; j < src.mNumVertices; ++j)
        {
            auto& v = vertices[j];
            v.position = vector3(src.mVertices[j]);
            v.normal   = vector3(src.mNormals[j]);
            v.tangent  = vector3(src.mTangents[j]);
            v.uv       = {src.mTextureCoords[0][j].x, src.mTextureCoords[0][j].y};
        }

        for(unsigned j = 0; j < src.mNumBones; ++j)
        {
            const auto& bone = *src.mBones[j];
            auto node        = nodes.find(bone.mName.C_Str());
            if(node == nodes.end()) return false;

            auto& joint = mJoints[node->second];
            if(joint.bone < 0)
            {
                if(mOffsets.size() >= MAX_BONES) return false;

                joint.bone = static_cast<int>(mOffsets.size());
                mOffsets.push_back(toMatrix(bone.mOffsetMatrix));
            }

            for(unsigned k = 0; k < bone.mNumWeights; ++k)
            {
                const auto& weight = bone.mWeights[k];
                auto& v            = vertices[weight.mVertexId];

                // 頂点ごとに最大4本のボーンの影響を記録する
                for(int slot = 0; slot < 4; ++slot)
                {
                    if(v.weights[slot] != 0.0f) continue;

                    v.indices[slot] = joint.bone;
                    v.weights[slot] = weight.mWeight;
                    break;
                }
            }
        }

        std::vector<uint32_t> indices;
        indices.reserve(src.mNumFaces * 3);

        for(unsigned j = 0; j < src.mNumFaces; ++j)
        {
            const auto& face = src.mFaces[j];
            if(face.mNumIndices != 3) return false;

            indices.insert(indices.end(), face.mIndices, face.mIndices + 3);
        }

        // 元FBXのMannequin参照を、同梱されている部位別Armature画像に対応させる
        aiString raw;
        scene->mMaterials[src.mMaterialIndex]->Get(AI_MATKEY_NAME, raw);
        const String name = raw.C_Str();
        if(!name.starts_with("M_")) return false;

        auto material = std::make_shared<MATERIAL>();
        material->name = WString(name.begin(), name.end());
        const WString path = L"Data/Assets/character/texture/Armature_" + material->name.substr(2);
        material->pTextures[TEX_DIFFUSE] = ResourceCache::acquireTexture(path + L"_AlbedoTransparency.tif");
        material->pTextures[TEX_NORMAL]  = ResourceCache::acquireTexture(path + L"_Normal.tif", 0, false);
        if(!material->pTextures[TEX_DIFFUSE] || !material->pTextures[TEX_NORMAL]) return false;

        auto& mesh = meshes->emplace_back();
        mesh.pMaterial  = material;
        mesh.indexCount = static_cast<UINT>(indices.size());
        mesh.stride     = sizeof(Vertex);

        // 手足の振りとジャンプ姿勢も含めた、センチメートル単位の境界
        mesh.bounds = BoundingBox({0, 100, 0}, {130, 150, 130});
        if(!DirectXManager::createBuffer(vertices.data(), static_cast<UINT>(vertices.size() * sizeof(Vertex)),
               D3D11_BIND_VERTEX_BUFFER, mesh.pVertex.GetAddressOf()) ||
           !DirectXManager::createBuffer(indices.data(), static_cast<UINT>(indices.size() * sizeof(uint32_t)),
               D3D11_BIND_INDEX_BUFFER, mesh.pIndex.GetAddressOf())) return false;
    }

    const char* names[] =
    {
        "Stand--Idle", "Locomotion--Walk_N", "Locomotion--Run_N", "Jump--Jump",
        "Jump--InAir", "Locomotion--Walk_N_Land", "Locomotion--Run_N_Land"
    };
    static_assert(std::size(names) == static_cast<size_t>(Motion::Count));

    for(size_t i = 0; i < mClips.size(); ++i)
    {
        if(!loadClip(mClips[i], String(ROOT) + "animations/" + names[i] + ".anim.fbx")) return false;
    }

    mMeshes = meshes;
    mShader = ResourceCache::acquireShader<SkinnedModel>(shaderPath);
    if(!mShader || !DirectXManager::createBuffer(nullptr, MAX_BONES * sizeof(XMMATRIX),
        D3D11_BIND_CONSTANT_BUFFER, mBoneBuffer.GetAddressOf())) return false;

    // 粗さ・金属度マップのないマネキンは半光沢の樹脂として扱う
    setMaterial({1, 1, 1, 0}, 0.36f, 0.0f);
    setScale(0.01f, 0.01f, 0.01f);
    animate(Motion::Idle, 0.0f);
    return true;
}

// -------------------------------------------------------------------
// スキンモデルの更新
// -------------------------------------------------------------------
void SkinnedModel::update()
{
    if(!isControlled()) animate(Motion::Idle, Display::FrameController::getDeltaTime());
    Model::update();
}

// -------------------------------------------------------------------
// モーションデータの読み込み
// -------------------------------------------------------------------
bool SkinnedModel::loadClip(Clip& clip, const String& path)
{
    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFile(path, aiProcess_ConvertToLeftHanded);
    if(!scene || !scene->HasAnimations()) return false;

    const auto& anim = *scene->mAnimations[0];
    if(anim.mDuration <= 0 || anim.mTicksPerSecond <= 0) return false;

    clip.duration = static_cast<float>(anim.mDuration / anim.mTicksPerSecond);
    const size_t last = static_cast<size_t>((std::max)(1.0, std::round(anim.mDuration)));
    clip.frames.resize(last + 1, std::vector<Pose>(mJoints.size()));

    // 同梱のクリップは1 tickが1フレーム。補助ノードを含めて名前で対応させる
    std::unordered_map<String, const aiNodeAnim*> tracks;

    // 関節名とアニメーションの対応付け
    for(unsigned i = 0; i < anim.mNumChannels; ++i)
    {
        auto* track = anim.mChannels[i];
        tracks.emplace(track->mNodeName.C_Str(), track);
    }

    if(!tracks.contains("Hips")) return false;
    for(size_t i = 0; i < mJoints.size(); ++i)
    {
        const auto& joint = mJoints[i];
        auto it           = tracks.find(joint.name);
        const auto* track = it == tracks.end() ? nullptr : it->second;
        unsigned r        = 0, p = 0;

        for(size_t frame = 0; frame <= last; ++frame)
        {
            Pose& pose = clip.frames[frame][i];
            pose = joint.bind;
            if(!track) continue;

            // FBXの時刻変換で整数tickに生じる微小な丸め誤差を吸収する
            const double tick = anim.mDuration * frame / last + 1.0e-6;

            if(track->mNumRotationKeys)
            {
                const auto* keys = track->mRotationKeys;
                while(r + 1 < track->mNumRotationKeys && keys[r + 1].mTime <= tick) ++r;
                pose.rotation = quaternion(keys[r].mValue);
            }

            // 手足の長さは本体のバインド姿勢を維持し、腰だけ移動キーを使う
            if(joint.name == "Hips" && track->mNumPositionKeys)
            {
                const auto* keys = track->mPositionKeys;
                while(p + 1 < track->mNumPositionKeys && keys[p + 1].mTime <= tick) ++p;
                pose.position = vector3(keys[p].mValue);
            }
        }
    }

    return true;
}

// -------------------------------------------------------------------
// モーションの補間とボーン行列の更新
// -------------------------------------------------------------------
void SkinnedModel::animate(Motion motion, float seconds)
{
    if(motion != mMotion)
    {
        for(auto& joint : mJoints) joint.previous = joint.current;
        mMotion = motion;
        mTime   = 0;
        mBlend  = 0;
    }

    const auto& clip = mClips[static_cast<size_t>(motion)];
    mTime  = std::fmod(mTime + seconds, clip.duration);
    mBlend = (std::min)(1.0f, mBlend + seconds / 0.14f);
    const float frame      = mTime / clip.duration * static_cast<float>(clip.frames.size() - 1);
    const size_t index     = (std::min)(static_cast<size_t>(frame), clip.frames.size() - 2);
    const float fraction   = frame - static_cast<float>(index);
    const auto interpolate = [](const Pose& a, const Pose& b, float t)
    {
        Pose result;
        XMStoreFloat4(&result.rotation, XMQuaternionSlerp(XMLoadFloat4(&a.rotation), XMLoadFloat4(&b.rotation), t));
        XMStoreFloat3(&result.position, XMVectorLerp(XMLoadFloat3(&a.position), XMLoadFloat3(&b.position), t));
        return result;
    };

    std::array<XMMATRIX, MAX_BONES> palette = {};
    for(size_t i = 0; i < mJoints.size(); ++i)
    {
        auto& joint       = mJoints[i];
        const Pose sample = interpolate(clip.frames[index][i], clip.frames[index + 1][i], fraction);
        joint.current = mBlend < 1.0f ? interpolate(joint.previous, sample, mBlend) : sample;
        XMMATRIX local = XMMatrixRotationQuaternion(XMLoadFloat4(&joint.current.rotation));
        local.r[3]   = XMVectorSetW(XMLoadFloat3(&joint.current.position), 1.0f);
        joint.global = joint.parent < 0 ? local : local * mJoints[joint.parent].global;

        // 描画に使うボーンだけをバインド姿勢からの変換に直す
        if(joint.bone >= 0)
        {
            palette[joint.bone] = XMMatrixTranspose(mOffsets[joint.bone] * joint.global);
        }
    }

    DirectXManager::getContext()->UpdateSubresource(mBoneBuffer.Get(), 0, nullptr, palette.data(), 0, 0);
}
