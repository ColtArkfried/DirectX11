#pragma once
#include <functional>
#include <optional>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include "../Common.h"
#include "../Scene/BaseObject.h"
#include "../Scene/Character.h"
#include "../Display/EffectSystem.h"
#include "../Scene/Light.h"
#include "../Scene/Camera.h"
#include "ObjectManager.h"

// -------------------------------------------------------------------
// namespace Ark::Control;
// -------------------------------------------------------------------
namespace Ark
{
    namespace Control
    {
        // -------------------------------------------------------------------
        // JSONのオブジェクト1つ分の指定
        // 指定の無い項目は std::nullopt になり、クラスの既定値がそのまま使われる。
        // -------------------------------------------------------------------
        struct SceneObjectDesc
        {
            WString                          type;      // "type"     登録した型名(例: L"TextureModel")
            WString                          shader;    // モデル用のHLSLパス
            std::optional<WString>           model;     // "model"    モデルのキー(例: L"ground" / L"ground/broken")
            std::optional<WString>           texture;   // "texture"  テクスチャ名(解決方法は各オブジェクトが決める)
            std::optional<Scene::CameraSettings> camera;
            std::optional<XMFLOAT3> lookAt;
            XMFLOAT4 baseColor = {1, 1, 1, 0};
            float roughness    = 0.65f;
            float metallic     = 0.0f;
            std::optional<Scene::CharacterSettings> character; // 描画型から独立した制御設定
            bool cameraIgnore = false;
            Display::EffectSettings effects;
            std::optional<Scene::Light> light;       // 検証済みの光源設定
            std::optional<XMFLOAT3> position;  // "position" ワールド座標
            std::optional<XMFLOAT3> rotation;  // "rotation" JSONでは度(degree)。ここではラジアンに変換済み
            std::optional<XMFLOAT3> scale;     // "scale"    数値1つなら xyz 同じ値
        };

        struct StartupSettings
        {
            std::string scene;
            bool character = false;
            WString characterShader;
        };

        /* -------------------------------------------------------------------
         シーンビルダー  JSONの記述に従って、オブジェクトを生成・配置する。

        使い方
            // 1. 生成できる型を登録する(JSONの "type" に書く名前)
            ObjectManager::setupAll();

            // 2. JSONを読み込む(各オブジェクトの生成時に setup() を呼ぶ)
            SceneBuilder::load(L"Scene/test.json");

        JSONの例
            {
                "objects": [
                    { "type": "Camera" },
                    { "type": "TextureModel", "model": "ground",
                      "position": [0, 0, 0], "rotation": [0, 90, 0], "scale": 1 }
                ]
            }

        ・registerModel で登録した型は "model" が必須(ObjectManager::createObject<T>(model) で生成する)
        ・registerType で登録した型は "model" を指定するとエラー
        ・モデルの読み込みに失敗した場合も、シーン全体を取り消す(生成済みのものは破棄される)
         ------------------------------------------------------------------- */
        class SceneBuilder
        {
        public:

            static const Scene::FlightSettings& getFlightSettings(void) { return mFlightSettings; }
            static bool loadStartup(StartupSettings& settings);
            static void registerCharacter();
            static void registerLight(const WString& typeName, Scene::LightType type);

            // -------------------------------------------------------------------
            // FBXを読み込まない型(カメラ・ライト・スカイボックスなど)を登録する
            // T は Scene::BaseObject の派生で、引数なしで生成できること
            // -------------------------------------------------------------------
            template<typename T>
            static void registerType(const WString& typeName)
            {
                static_assert(!std::is_base_of_v<Scene::Model, T>, "Model の派生クラスは registerModel で登録してください");

                registerFactory(typeName, false, [](const SceneObjectDesc& desc) -> Scene::BaseObject*
                {
                    T* obj = ObjectManager::createObject<T>();
                    return applyDesc(obj, desc);
                }, std::nullopt, std::is_same_v<T, Scene::Camera>);
            }
            // -------------------------------------------------------------------
            // Scene::Model の派生クラスを登録する
            // T は引数なしで生成でき、T::VERTEX と T::VERTEX_INFO を持つこと
            // JSONでは "model" が必須。
            // -------------------------------------------------------------------
            template<typename T>
            static void registerModel(const WString& typeName)
            {
                static_assert(std::is_base_of_v<Scene::Model, T>, "registerModel には Scene::Model の派生クラスを指定してください");

                registerFactory(typeName, true, [](const SceneObjectDesc& desc) -> Scene::BaseObject*
                {
                    if(!desc.model)
                    {
                        return nullptr; // parse で検証済みのため通常は来ない
                    }

                    T* obj = ObjectManager::createObject<T>(*desc.model, desc.shader);
                    if(obj)
                    {
                        obj->setCameraIgnore(desc.cameraIgnore);
                        obj->setEffects(desc.effects);
                        obj->setMaterial(desc.baseColor, desc.roughness, desc.metallic);
                    }
                    return applyDesc(obj, desc);
                });
            }

            // JSONファイルを読み込んで、オブジェクトを生成する
            // 記述に1つでも誤りがあれば、何も生成せずに false を返す
            static bool load(const WString& jsonPath);

            // JSONの文字列から、オブジェクトを生成する
            static bool loadFromText(const std::string& jsonText);

        private:

            // クラスをインスタンス化せず関数を呼び出す設計のため削除
            SceneBuilder(void) = delete;
            SceneBuilder(const SceneBuilder&) = delete;
            ~SceneBuilder(void) = delete;
            SceneBuilder& operator=(const SceneBuilder&) = delete;

            typedef std::function<Scene::BaseObject* (const SceneObjectDesc&)> Factory;

            // 登録された型の情報
            struct FactoryEntry
            {
                Factory create;
                bool isCamera = false;
                std::optional<Scene::LightType> lightType;
                bool    requiresModel = false; // true なら JSON に "model" が必須(false なら指定不可)
            };

            static void registerFactory(const WString& typeName, bool requiresModel, Factory factory,
                std::optional<Scene::LightType> lightType = std::nullopt, bool isCamera = false);

            // JSONの文字列を解析して、検証済みの指定の配列にする(失敗したら例外)
            static Scene::FlightSettings parse(const std::string& jsonText, std::vector<SceneObjectDesc>& out);

            // -------------------------------------------------------------------
            // 指定のあった項目(position / rotation / scale)だけを、オブジェクトに反映する
            // ※model は生成時に createObject へ渡すので、ここでは扱わない
            // セッターが無いクラスに対しては、警告を出して無視する
            // -------------------------------------------------------------------
            template<typename T>
            static T* applyDesc(T* obj, const SceneObjectDesc& desc)
            {
                if(!obj) return nullptr;

                if(desc.position)
                {
                    obj->setPosition(*desc.position);
                }

                if constexpr(std::is_same_v<T, Scene::Camera>)
                {
                    if(desc.lookAt) obj->setLookAt(*desc.lookAt);
                    if(desc.camera) obj->setSettings(*desc.camera);
                }

                if(desc.rotation)
                {
                    if constexpr(requires { obj->setRotation(*desc.rotation); })
                    {
                        obj->setRotation(*desc.rotation);
                    }
                    else
                    {
                        DUMP(L"警告:rotation が指定されましたが、このクラスには setRotation(XMFLOAT3) が無いので無視します");
                    }
                }

                if(desc.scale)
                {
                    if constexpr(requires { obj->setScale(*desc.scale); })
                    {
                        obj->setScale(*desc.scale);
                    }
                    else
                    {
                        DUMP(L"警告:scale が指定されましたが、このクラスには setScale(XMFLOAT3) が無いので無視します");
                    }
                }

                if(desc.texture)
                {
                    if constexpr(requires { obj->setTextureName(*desc.texture); })
                    {
                        if(!obj->setTextureName(*desc.texture))
                        {
                            obj->deleteObject();
                            return nullptr;
                        }
                    }
                    else
                    {
                        DUMP(L"警告:texture が指定されましたが、このクラスには setTextureName(WString) が無いので無視します");
                    }
                }
                return obj;
            }

            // 型名 → 生成関数
            inline static Scene::FlightSettings mFlightSettings; // 読み込んだシーンの飛行設定

            inline static std::unordered_map<WString, FactoryEntry> mFactories;
        };
    }
}
