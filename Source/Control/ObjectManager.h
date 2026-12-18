#pragma once

#include "../Common.h"
#include "../Utility.h"
#include "../Scene/BaseObject.h"
#include "ModelCache.h"
#include <memory>
#include <new>
#include <type_traits>
#include <typeindex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Ark::Scene
{
    class Character;
    class Camera;
    class Light;
    class Skybox;
    class Model;
    class SkinnedModel;
}

// -------------------------------------------------------------------
// namespace Ark::Control;
// -------------------------------------------------------------------
namespace Ark
{
    namespace Control
    {
        // -------------------------------------------------------------------
        // Scene::BaseObject の生成、更新、破棄
        // -------------------------------------------------------------------
        class ObjectManager
        {
        public:
            // -------------------------------------------------------------------
            // オブジェクトの生成と登録
            // -------------------------------------------------------------------
            template<typename T, typename... Args>
            static T* createObject(Args&&... args)
            {
                static_assert(std::is_base_of_v<Scene::BaseObject, T>);

                // 登録が完了するまでは初期化に失敗しても必ず破棄する
                const auto discard = [](T* obj) { destroy(obj); };
                std::unique_ptr<T, decltype(discard)> obj(nullptr, discard);

                // 頂点型を持つモデルだけメッシュを共有する。スキンモデルは専用の読み込みを行う
                if constexpr(std::is_base_of_v<Scene::Model, T> && requires { typename T::VERTEX; })
                {
                    const auto load = [&obj](const WString& key, const WString& shaderPath = {}, auto&&... params)
                    {
                        MeshListPtr meshes = ModelCache::acquireMeshes<T>(key);
                        if(!meshes) return;

                        ShaderPtr shader = ResourceCache::acquireShader<T>(shaderPath);
                        if(!shader) return;

                        obj.reset(construct<T>(std::forward<decltype(params)>(params)...));
                        if constexpr(std::is_same_v<T, Scene::PrimitiveModel>)
                        {
                            obj->setShape(key);
                        }

                        obj->attach(meshes, shader);
                    };

                    load(std::forward<Args>(args)...);
                    if(!obj)
                    {
                        ModelCache::releaseUnusedResources();
                        return nullptr;
                    }
                }
                else
                {
                    obj.reset(construct<T>(std::forward<Args>(args)...));
                }

                obj->setup();
                registerObject(obj.get());
                return obj.release();
            }

            // シーンの初期設定と更新
            static void setupAll(void);
            static void updateAll(void);

            // 削除フラグ(mDeleteFlag)が立っているオブジェクトを一括破棄
            // 破棄したものがあれば、未使用になったリソースも解放する
            static void removeGarbage(void);

            // シーン読み込み中に追加したオブジェクトの破棄
            static void rollback(size_t first);

            // 全オブジェクトとプールの破棄
            static void cleanupAll(void);

            // 管理中のオブジェクトの参照
            static size_t getObjectCount(void) { return mAllObjects.size(); }
            static const std::vector<Scene::Character*>& getCharacters(void) { return mCharacters; }
            static Scene::Camera* getMainCamera(void) { return mCameras.empty() ? nullptr : mCameras.front(); }
            static const std::vector<Scene::Light*>& getLights(void) { return mLights; }
            static const std::vector<Scene::Skybox*>& getSkyboxes(void) { return mSkyboxes; }
            static const std::vector<Scene::Model*>& getModels(void) { return mModels; }

        private:

            // クラスをインスタンス化せず関数を呼び出す設計のため削除
            ObjectManager(void) = delete;
            ObjectManager(const ObjectManager&) = delete;
            ~ObjectManager(void) = delete;
            ObjectManager& operator=(const ObjectManager&) = delete;

            /*------------------------------------------------------
            // オブジェクト管理
            ------------------------------------------------------*/

            // -------------------------------------------------------------------
            // 使用頻度に合わせて一度に確保する個数を決める
            // -------------------------------------------------------------------
            template<typename T>
            static constexpr size_t chunkCount(void)
            {
                if constexpr(std::is_same_v<T, Scene::Camera> || std::is_same_v<T, Scene::Skybox>)
                {
                    return 1;
                }
                else if constexpr(std::is_same_v<T, Scene::Light> || std::is_same_v<T, Scene::SkinnedModel>)
                {
                    return 8;
                }
                else if constexpr(std::is_same_v<T, Scene::PrimitiveModel>)
                {
                    return 64;
                }
                else
                {
                    return 32;
                }
            }

            // -------------------------------------------------------------------
            // 派生型ごとのプールから領域を取得して構築
            // -------------------------------------------------------------------
            template<typename T, typename... Args>
            static T* construct(Args&&... args)
            {
                auto& pool   = mPools.try_emplace(typeid(T), std::in_place_type<T>, chunkCount<T>()).first->second;
                void* memory = pool.allocate();

                try
                {
                    return ::new(memory) T(std::forward<Args>(args)...);
                }
                catch(...)
                {
                    pool.release(memory);
                    throw;
                }
            }

            static void destroy(Scene::BaseObject* obj) noexcept;

            // -------------------------------------------------------------------
            // Swap and Pop
            // -------------------------------------------------------------------
            template<typename T>
            static void swapAndPopGarbage(std::vector<T*>& vec)
            {
                for(size_t i = 0; i < vec.size(); )
                {
                    if(vec[i]->getDeleteFlag())
                    {
                        vec[i] = vec.back();
                        vec.pop_back();
                    }
                    else
                    {
                        ++i;
                    }
                }
            }

            // 識別タイプごとの一覧に登録
            static void registerObject(Scene::BaseObject* obj);

            // 全てのBaseObjectのポインタを保持するマスター配列
            static std::vector<Scene::BaseObject*> mAllObjects;

            // 各カテゴリごとに区切った参照用配列
            static std::vector<Scene::Character*> mCharacters;
            static std::vector<Scene::Camera*>    mCameras;
            static std::vector<Scene::Light*>     mLights;
            static std::vector<Scene::Skybox*>    mSkyboxes;
            static std::vector<Scene::Model*>     mModels;

            // 派生型ごとのメモリプール
            static std::unordered_map<std::type_index, Utility::MemoryPool> mPools;
        };
    }
}
