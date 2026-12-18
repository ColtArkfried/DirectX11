#pragma once

// 内部で使用する標準ライブラリ
#include <d3d11.h>
#include <DirectXCollision.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <memory>
#include <new>
#include <typeindex>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "../Device.h"
#include "ResourceCache.h"

namespace Ark::Scene
{
    class PrimitiveModel;
    class TextureModel;
}

// -------------------------------------------------------------------
// namespace Ark::Control;
// -------------------------------------------------------------------
namespace Ark
{
    namespace Control
    {
        // -------------------------------------------------------------------
        // リソースの型
        // すべて shared_ptr で共有され、ModelCache のキャッシュと
        // 使用中のオブジェクトが持つ。use_count() == 1 になったら未使用。
        // -------------------------------------------------------------------

        // テクスチャのスロット定義
        enum TEXTURE_TYPE
        {
            TEX_DIFFUSE  = 0, // Slot 0: メインカラー
            TEX_DIFFUSE2 = 1, // Slot 1: サブカラー/バンプ用カラー
            TEX_NORMAL   = 2, // Slot 2: 法線マップ
            TEX_SPECULAR = 3, // Slot 3: スペキュラマップ
            TEX_MAX
        };

        // マテリアル(モデルをまたいで共有される。読み込み後は変更しない)
        struct MATERIAL
        {
            WString    name;
            TexturePtr maskMap; // 金属度・遮蔽・滑らかさの共通マスク
            TexturePtr pTextures[TEX_MAX]; // 無いスロットは nullptr
        };

        // メッシュ
        struct MESH_RESOURCE
        {
            ComPtr<ID3D11Buffer> pVertex;
            ComPtr<ID3D11Buffer> pIndex;
            std::vector<XMFLOAT3> positions; // 静的モデルの衝突判定用
            std::vector<uint32_t> indices;
            BoundingBox bounds; // メッシュのローカル空間での境界
            UINT indexCount = 0;
            UINT stride     = 0; // 頂点1つのサイズ
            std::shared_ptr<const MATERIAL> pMaterial; // 使用するマテリアル(常に有効)
        };
        typedef std::shared_ptr<const std::vector<MESH_RESOURCE>> MeshListPtr;

        // -------------------------------------------------------------------
        // モデルの読み込みとメッシュ、マテリアルの共有
        // -------------------------------------------------------------------
        class ModelCache
        {
        public:
            ModelCache(void) = delete;

            // メッシュの取得(未読み込みなら読み込む)。失敗したら nullptr
            // 同じモデルでも、頂点の型が違えば別々に保持する
            template<typename T> static MeshListPtr acquireMeshes(const WString& name);

            // 読み込み済みのマテリアルを取得する(無ければ nullptr)
            static std::shared_ptr<const MATERIAL> getMaterial(const WString& materialKey);

            // モデルのメッシュのマテリアルを差し替える(他のモデルのマテリアルも指定できる)
            // ※そのモデルを使っている全オブジェクトに反映される
            static bool setMaterial(const WString& modelKey, size_t meshIndex, const WString& materialKey);

            // どのオブジェクトからも使われていないリソースを解放する
            // (シーン切り替え時などに単独で呼んでもよい)
            static void releaseUnusedResources(void);

            // すべてのリソースを破棄する
            static void releaseAllResources(void);

        private:
            // Assimpの型を使わない形に取り出したモデルデータ(頂点の型 T に変換する前の状態)
            struct IMPORTED_MESH
            {
                std::vector<XMFLOAT3> positions;
                std::vector<XMFLOAT3> normals;
                std::vector<XMFLOAT2> uvs;
                std::vector<XMFLOAT3> tangents;
                std::vector<uint32_t>          indices;
                size_t                         materialIndex = 0; // IMPORTED_MODEL::materials の番号
            };

            struct IMPORTED_MODEL
            {
                std::vector<IMPORTED_MESH>                   meshes;
                std::vector<std::shared_ptr<const MATERIAL>> materials;
                std::vector<WString>                         materialKeys; // materials と同じ並び
            };

            static bool buildPrimitive(const WString& key, IMPORTED_MODEL& out);

            // ファイルを読み込み、モデルデータとマテリアルを作る(Assimp を使う部分)
            static bool importModel(const WString& key, bool needsTangents, IMPORTED_MODEL& out);

            // モデルのマテリアルを登録する(モデルの構築が成功した後に呼ぶ)
            static void commitMaterials(const WString& key, const IMPORTED_MODEL& imported);

            // モデルのマテリアルの登録を外す
            static void unregisterMaterials(const WString& modelKey);

            // モデルのキー → 頂点の型 → メッシュの一覧
            static std::unordered_map<WString, std::unordered_map<std::type_index, std::shared_ptr<std::vector<MESH_RESOURCE>>>> mMeshes;

            // マテリアルのキー → マテリアル
            static std::unordered_map<WString, std::shared_ptr<const MATERIAL>> mMaterials;

            // モデルのキー → そのモデルのマテリアルのキー(破棄時に登録を外すため)
            static std::unordered_map<WString, std::vector<WString>> mModelMaterialKeys;
        };

        // -------------------------------------------------------------------
        // メッシュの取得(頂点の型 V への変換とバッファ作成)
        // -------------------------------------------------------------------
        template<typename T>
        MeshListPtr ModelCache::acquireMeshes(const WString& name)
        {
            using V = typename T::VERTEX;
            constexpr bool primitive     = std::is_same_v<T, Scene::PrimitiveModel>;
            const WString key            = primitive ? L"primitive:" + name : name;
            const std::type_index format = typeid(V);

            // キャッシュに存在すれば、それを返す
            auto modelIt = mMeshes.find(key);
            if(modelIt != mMeshes.end())
            {
                auto formatIt = modelIt->second.find(format);
                if(formatIt != modelIt->second.end())
                {
                    return formatIt->second;
                }
            }

            // 頂点形式に接線が含まれる場合だけ、読み込み時に接線を計算する
            constexpr bool needsTangents = requires(V v) { v.tangent; };
            IMPORTED_MODEL imported;
            if constexpr(primitive)
            {
                if(!buildPrimitive(name, imported)) return nullptr;
            }
            else if(!importModel(key, needsTangents, imported))
            {
                return nullptr;
            }

            auto meshes = std::make_shared<std::vector<MESH_RESOURCE>>();

            for(IMPORTED_MESH& src : imported.meshes)
            {
                // 頂点の型 V に変換
                std::vector<V> vertices;
                vertices.reserve(src.positions.size());

                for(size_t i = 0; i < src.positions.size(); ++i)
                {
                    V vertex;

                    vertex.position = src.positions[i];
                    vertex.normal   = src.normals[i];
                    vertex.uv       = src.uvs[i];

                    // タンジェント(頂点の型が持っている場合のみ)
                    if constexpr(needsTangents)
                    {
                        vertex.tangent = src.tangents[i];
                    }

                    vertices.push_back(vertex);
                }

                if(src.positions.empty() || src.indices.empty()) continue;
                MESH_RESOURCE mesh;
                BoundingBox::CreateFromPoints(mesh.bounds, src.positions.size(), src.positions.data(), sizeof(XMFLOAT3));
                mesh.indexCount = static_cast<UINT>(src.indices.size());
                mesh.stride     = static_cast<UINT>(sizeof(V));
                mesh.pMaterial  = imported.materials[src.materialIndex];

                // 頂点バッファ作成
                if(!Device::DirectXManager::createBuffer(
                    vertices.data(), static_cast<UINT>(sizeof(V) * vertices.size()),
                    D3D11_BIND_VERTEX_BUFFER, mesh.pVertex.GetAddressOf()))
                {
                    DEBUGBREAK(L"エラー:バーテックスバッファの作成に失敗しました");
                    return nullptr;
                }

                // インデックスバッファ作成
                if(!Device::DirectXManager::createBuffer(
                    src.indices.data(), static_cast<UINT>(sizeof(uint32_t) * src.indices.size()),
                    D3D11_BIND_INDEX_BUFFER, mesh.pIndex.GetAddressOf()))
                {
                    DEBUGBREAK(L"エラー:インデックスバッファの作成に失敗しました");
                    return nullptr;
                }

                if constexpr(std::is_same_v<T, Scene::TextureModel> || primitive)
                {
                    mesh.positions = std::move(src.positions);
                    mesh.indices   = std::move(src.indices);
                }
                meshes->push_back(std::move(mesh));
            }

            // 最後まで成功したので、マテリアルとモデルを登録する
            commitMaterials(key, imported);
            mMeshes[key][format] = meshes;

            return meshes;
        }
    }
}
