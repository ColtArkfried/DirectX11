#include "../Common.h"
#include "../Scene.h"
#include "../Control.h"
#include "../Display.h"
#include <unordered_set>

#include <nlohmann/json.hpp>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

using json = nlohmann::json;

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

    // -------------------------------------------------------------------
    // Shader ディレクトリからの相対パスを解決する
    // -------------------------------------------------------------------
    WString shaderPath(const json& value)
    {
        const std::filesystem::path path(utf8ToWide(value.get<std::string>()));
        if(path.has_root_path() || path.extension() != L".hlsl" || path.native().find(L'\0') != WString::npos)
        {
            throw std::runtime_error("shader には .hlsl ファイルを指定してください");
        }

        for(const auto& part : path)
        {
            if(part == L"..") throw std::runtime_error("shader に .. は指定できません");
        }

        return (*path.begin() == L"Shader" ? path : L"Shader" / path).generic_wstring();
    }

    // -------------------------------------------------------------------
    // "key": [x, y, z] を読む。キー自体が無ければ std::nullopt
    // -------------------------------------------------------------------
    std::optional<XMFLOAT3> readVec3(const json& obj, const char* key)
    {
        auto it = obj.find(key);
        if(it == obj.end()) return std::nullopt;

        if(!it->is_array() || it->size() != 3)
        {
            throw std::runtime_error(std::string(key) + " は [x, y, z] の形で指定してください");
        }

        // 座標の各成分が数値か確認する
        for(const json& v : *it)
        {
            if(!v.is_number())
            {
                throw std::runtime_error(std::string(key) + " の要素は数値で指定してください");
            }
        }

        return XMFLOAT3((*it)[0].get<float>(), (*it)[1].get<float>(), (*it)[2].get<float>());
    }

    // -------------------------------------------------------------------
    // 飛行範囲と速度の読み込み
    // -------------------------------------------------------------------
    FlightSettings readFlightSettings(const json& root)
    {
        FlightSettings settings;
        const auto bounds = [&](const char* key)
        {
            auto size = readVec3(root, key);
            if(size)
            {
                for(float value : {size->x, size->y, size->z})
                {
                    if(!std::isfinite(value) || value <= 0.0f)
                    {
                        throw std::runtime_error(std::string(key) + " には正の有限値を指定してください");
                    }
                }
            }
            return size;
        };

        settings.mapHalfExtents   = bounds("mapHalfExtents");
        settings.laserHalfExtents = bounds("laserHalfExtents");
        if(!root.contains("flightSettings")) return settings;

        const auto& flight = root.at("flightSettings");
        if(!flight.is_object()) throw std::runtime_error("flightSettings はオブジェクトで指定してください");

        settings.enabled = true;
        const std::unordered_map<std::string, float*> fields =
        {
            {"minSpeed", &settings.minSpeed},
            {"cruiseSpeed", &settings.cruiseSpeed},
            {"maxSpeed", &settings.maxSpeed},
            {"boostSpeed", &settings.boostSpeed},
            {"maxTurnSpeed", &settings.maxTurnSpeed},
            {"cruiseTurnSpeed", &settings.cruiseTurnSpeed},
            {"fastTurnSpeed", &settings.fastTurnSpeed},
            {"minTurnSpeed", &settings.minTurnSpeed},
            {"enemyCruiseSpeed", &settings.enemyCruiseSpeed},
            {"enemyMaxSpeed", &settings.enemyMaxSpeed},
            {"pursuitDistance", &settings.pursuitDistance},
            {"detectionRange", &settings.detectionRange},
            {"attackRange", &settings.attackRange},
            {"laserSpeed", &settings.laserSpeed},
            {"laserLifetime", &settings.laserLifetime},
            {"farClip", &settings.farClip},
            {"boostDuration", &settings.boostDuration},
            {"boostRecovery", &settings.boostRecovery},
            {"missileRange", &settings.missileRange},
            {"missileSpeed", &settings.missileSpeed},
            {"missileReload", &settings.missileReload},
            {"flareReload", &settings.flareReload},
        };

        for(auto it = flight.begin(); it != flight.end(); ++it)
        {
            const auto field = fields.find(it.key());
            if(field == fields.end()) throw std::runtime_error("flightSettings の未知のキー: " + it.key());

            if(!it->is_number()) throw std::runtime_error("flightSettings には数値を指定してください: " + it.key());
            const float value = it->get<float>();
            if(!std::isfinite(value) || value < 0 || (value == 0 && it.key() != "minSpeed"))
            {
                throw std::runtime_error("flightSettings の数値が不正です: " + it.key());
            }
            *field->second = value;
        }

        // 補間区間の逆転とゼロ除算を防ぐ
        if(!(settings.minSpeed < settings.cruiseSpeed && settings.cruiseSpeed < settings.maxSpeed &&
             settings.maxSpeed < settings.boostSpeed && settings.maxTurnSpeed >= settings.cruiseTurnSpeed &&
             settings.cruiseTurnSpeed >= settings.fastTurnSpeed && settings.fastTurnSpeed >= settings.minTurnSpeed &&
             settings.enemyCruiseSpeed <= settings.enemyMaxSpeed && settings.pursuitDistance < settings.attackRange &&
             settings.attackRange <= settings.detectionRange && settings.farClip > 0.1f))
        {
            throw std::runtime_error("flightSettings の速度、旋回速度、交戦距離、描画距離を確認してください");
        }

        return settings;
    }

    // -------------------------------------------------------------------
    // 光源専用の項目を検証する。平行光源は向き、点光源は位置と範囲を使う
    // -------------------------------------------------------------------
    Light parseLight(const json& o, LightType type)
    {
        Light light(type);
        for(auto it = o.begin(); it != o.end(); ++it)
        {
            const auto& key = it.key();
            if(key == "diffuseOnly")
            {
                if(!it->is_boolean()) throw std::runtime_error("diffuseOnly は真偽値で指定してください");
                light.setDiffuseOnly(it->get<bool>());
                continue;
            }

            if(key == "type" || key == "color" || key == "intensity") continue;
            if(type == LightType::ePoint && (key == "position" || key == "range")) continue;
            if(type == LightType::eDirectional && key == "direction") continue;

            throw std::runtime_error("この光源には指定できません: " + key);
        }

        if(auto position = readVec3(o, "position"))
        {
            if(!std::isfinite(position->x) || !std::isfinite(position->y) || !std::isfinite(position->z))
            {
                throw std::runtime_error("position は有限の座標を指定してください");
            }

            light.setPosition(*position);
        }

        if(auto direction = readVec3(o, "direction"); direction && !light.setDirection(*direction))
        {
            throw std::runtime_error("direction はゼロでない方向ベクトルを指定してください");
        }

        if(auto color = readVec3(o, "color"); color && !light.setColor(*color))
        {
            throw std::runtime_error("color は各成分が0以上のRGBで指定してください");
        }

        if(o.contains("intensity") && (!o["intensity"].is_number() || !light.setIntensity(o["intensity"].get<float>())))
        {
            throw std::runtime_error("intensity は0以上の数値を指定してください");
        }

        if(o.contains("range") && (!o["range"].is_number() || !light.setRange(o["range"].get<float>())))
        {
            throw std::runtime_error("range は0より大きい数値を指定してください");
        }

        return light;
    }

    // -------------------------------------------------------------------
    // JSONのオブジェクト1つ分を読む
    // -------------------------------------------------------------------
    void parseObject(const json& o, SceneObjectDesc& d)
    {
        // 書き間違い(positon など)を見逃さないよう、知らないキーはエラーにする
        for(auto it = o.begin(); it != o.end(); ++it)
        {
            const std::string& k = it.key();
            if(d.camera)
            {
                if(k == "lookAt" || k == "fogColor") continue;
                if(k == "shadows")
                {
                    d.camera->shadows = it->get<bool>();
                    continue;
                }

                float* setting = nullptr;
                if(k == "fogStart") setting = &d.camera->fogStart;
                if(k == "fogDensity") setting = &d.camera->fogDensity;
                if(k == "flashlightRange") setting = &d.camera->flashlightRange;
                if(k == "flashlightIntensity") setting = &d.camera->flashlightIntensity;
                if(k == "walkSpeed") setting = &d.camera->walkSpeed;
                if(setting)
                {
                    if(!it->is_number() || !std::isfinite(it->get<float>()) || it->get<float>() < 0.0f)
                    {
                        throw std::runtime_error(k + " は0以上の有限の数値を指定してください");
                    }

                    *setting = it->get<float>();
                    continue;
                }
            }

            if(o.contains("model") && k == "shader")
            {
                d.shader = shaderPath(*it);
                continue;
            }

            if(o.contains("model") && k == "cameraIgnore")
            {
                if(!it->is_boolean()) throw std::runtime_error("cameraIgnore は真偽値で指定してください");
                d.cameraIgnore = it->get<bool>();
                continue;
            }

            if(o.contains("model") && k == "baseColor")
            {
                XMFLOAT3 color;
                if(it->is_number())
                {
                    const float gray = it->get<float>();
                    color = {gray, gray, gray};
                }
                else
                {
                    color = *readVec3(o, "baseColor");
                }

                for(float value : {color.x, color.y, color.z})
                {
                    if(!(value >= 0 && value <= 1)) throw std::runtime_error("baseColor は0～1の数値またはRGBで指定してください");
                }

                d.baseColor = {color.x, color.y, color.z, 1};
                continue;
            }

            if(o.contains("model") && (k == "roughness" || k == "metallic"))
            {
                if(!it->is_number() || *it < 0 || *it > 1) throw std::runtime_error(k + " は0～1で指定してください");
                (k == "roughness" ? d.roughness : d.metallic) = it->get<float>();
                continue;
            }

            // モデルごとのエフェクト設定を検証する
            if(k == "effects" && o.contains("model"))
            {
                if(!it->is_object()) throw std::runtime_error("effects はオブジェクトで指定してください");
                for(auto& [key, value] : it->items())
                {
                    if(key == "radius")
                    {
                        if(!value.is_number() || !std::isfinite(value.get<float>()) || value.get<float>() < 0.0f)
                        {
                            throw std::runtime_error("effects.radius は0以上の有限の数値を指定してください");
                        }

                        d.effects.radius = value.get<float>();
                    }

                    else if(key == "spawn") d.effects.spawn = value.get<bool>();
                    else if(key == "contact") d.effects.contact = value.get<bool>();
                    else if(key == "destroy") d.effects.destroy = value.get<bool>();
                    else throw std::runtime_error("未知の effects キーです: " + key);
                }

                if(d.effects.contact && d.effects.radius <= 0.0f)
                {
                    throw std::runtime_error("接触エフェクトには正の effects.radius が必要です");
                }
                continue;
            }

            if(k != "type" && k != "model" && k != "position" && k != "rotation" && k != "scale" && k != "texture")
            {
                throw std::runtime_error("未知のキーです: " + k);
            }
        }

        // model(任意)
        if(o.contains("model"))
        {
            if(!o["model"].is_string())
            {
                throw std::runtime_error("model は文字列で指定してください");
            }

            d.model = utf8ToWide(o["model"].get<std::string>());
        }

        // position(任意)
        d.position = readVec3(o, "position");

        if(d.camera)
        {
            if(auto color = readVec3(o, "fogColor"))
            {
                if(XMVector3IsNaN(XMLoadFloat3(&*color)) ||
                   !XMVector3InBounds(XMLoadFloat3(&*color) - XMVectorReplicate(0.5f), XMVectorReplicate(0.5f)))
                {
                    throw std::runtime_error("fogColor の各成分は0から1の範囲で指定してください");
                }

                d.camera->fogColor = *color;
            }

            d.lookAt = readVec3(o, "lookAt");
            const XMFLOAT3 eye    = d.position.value_or(XMFLOAT3(0, 2, -10));
            const XMFLOAT3 target = d.lookAt.value_or(XMFLOAT3(0, 1, 0));
            const XMVECTOR dir    = XMLoadFloat3(&target) - XMLoadFloat3(&eye);
            if(XMVector3IsInfinite(dir) || XMVector3IsNaN(dir) ||
               XMVectorGetX(XMVector3LengthSq(XMVectorSetY(dir, 0))) < 1.0e-8f)
            {
                throw std::runtime_error("カメラの位置と注視点は水平方向に離してください");
            }
        }

        // rotation(任意)JSONは度、内部はラジアン
        d.rotation = readVec3(o, "rotation");
        if(d.rotation)
        {
            d.rotation->x = XMConvertToRadians(d.rotation->x);
            d.rotation->y = XMConvertToRadians(d.rotation->y);
            d.rotation->z = XMConvertToRadians(d.rotation->z);
        }

        // scale(任意)数値1つなら xyz 同じ値
        if(o.contains("scale") && o["scale"].is_number())
        {
            const float s = o["scale"].get<float>();
            d.scale = XMFLOAT3(s, s, s);
        }
        else
        {
            d.scale = readVec3(o, "scale");
        }

        // texture(任意)ファイル名
        if(o.contains("texture"))
        {
            if(!o["texture"].is_string())
            {
                throw std::runtime_error("texture はファイル名(文字列)で指定してください");
            }

            d.texture = utf8ToWide(o["texture"].get<std::string>());
        }
    }

    // -------------------------------------------------------------------
    // 操作設定を取り出し、残りを描画モデル共通の指定として検証する
    // -------------------------------------------------------------------
    void parseCharacter(const json& object, SceneObjectDesc& d, std::unordered_set<WString>& characterIds, bool& hasPlayer)
    {
        const auto& typeName = object.at("type").get_ref<const std::string&>();
        json character       = object;
        auto& settings       = d.character.emplace();
        settings.id = utf8ToWide(character.value("id", std::string{}));
        if(character.contains("id") && (settings.id.empty() || !characterIds.insert(settings.id).second))
        {
            throw std::runtime_error("キャラクターの id は空でない一意の文字列にしてください");
        }

        settings.flight = character.value("flight", false);
        character.erase("flight");
        settings.enemy = character.value("enemy", false);
        character.erase("enemy");

        if(character.contains("modelYaw"))
        {
            const float degrees = character.at("modelYaw").get<float>();
            if(!std::isfinite(degrees)) throw std::runtime_error("modelYaw は有限の角度を指定してください");
            settings.modelYaw = XMConvertToRadians(std::remainder(degrees, 360.0f));
            character.erase("modelYaw");
        }

        if(character.contains("control"))
        {
            if(character.contains("player")) throw std::runtime_error("control と player は併用できません");
            const auto control = character.at("control").get<std::string>();
            if(control == "none") settings.control = CharacterControl::None;
            else if(control == "user") settings.control = CharacterControl::User;
            else if(control == "program") settings.control = CharacterControl::Program;
            else if(control == "both") settings.control = CharacterControl::Both;
            else throw std::runtime_error("control は none, user, program, both から選んでください");
        }

        else if(character.value("player", false))
        {
            settings.control = CharacterControl::User;
        }

        if(settings.enemy && (!settings.flight || settings.control != CharacterControl::Program))
        {
            throw std::runtime_error("enemy には flight: true と control: program が必要です");
        }

        if((settings.control == CharacterControl::Program || settings.control == CharacterControl::Both) && settings.id.empty())
        {
            throw std::runtime_error("プログラム制御には id が必要です");
        }

        if(settings.control == CharacterControl::User || settings.control == CharacterControl::Both)
        {
            if(hasPlayer) throw std::runtime_error("ユーザー操作の対象は1体だけです");
            hasPlayer = true;
        }

        // 既存のモデル生成処理に描画とシェーダーの選択を任せる
        if(!character.contains("model")) character["model"] = "character";
        const auto key       = character.at("model").get<std::string>();
        const bool primitive = key == "cube" || key == "sphere";
        const auto renderer  = character.value("modelType", std::string(
            key == "character" ? "SkinnedModel" : primitive ? "PrimitiveModel" : "TextureModel"));
        if(typeName == "SkinnedModel" && renderer != "SkinnedModel")
        {
            throw std::runtime_error("SkinnedModel は人型専用です");
        }

        if(renderer == "SkinnedModel")
        {
            if(key != "character") throw std::runtime_error("SkinnedModel の model は character にしてください");
        }
        else
        {
            if(renderer == "PrimitiveModel")
            {
                if(!primitive) throw std::runtime_error("キャラクターの基本形状は cube または sphere です");
            }

            else if(renderer != "TextureModel" && renderer != "NormalMapModel")
            {
                throw std::runtime_error("未対応の modelType です: " + renderer);
            }

            d.type = utf8ToWide(renderer);
        }

        // 読み取り済みのキャラクター専用項目を共通の検証から除く
        for(const char* keyName : {"id", "control", "player", "modelType"}) character.erase(keyName);
        d.roughness = 0.36f;
        parseObject(character, d);
    }
}

// -------------------------------------------------------------------
// キャラクターの生成処理を登録
// -------------------------------------------------------------------
void SceneBuilder::registerCharacter()
{
    registerFactory(L"Character", true, [](const SceneObjectDesc& desc) -> BaseObject*
    {
        auto* character = ObjectManager::createObject<SkinnedModel>();
        if(!character->loadCharacter(desc.shader))
        {
            character->deleteObject();
            return nullptr;
        }

        character->setMaterial(desc.baseColor, desc.roughness, desc.metallic);
        character->setEffects(desc.effects);
        character->setCameraIgnore(desc.cameraIgnore);
        return applyDesc(character, desc);
    });
}

// -------------------------------------------------------------------
// 光源の生成処理を登録
// -------------------------------------------------------------------
void SceneBuilder::registerLight(const WString& typeName, LightType type)
{
    registerFactory(typeName, false, [](const SceneObjectDesc& desc) -> BaseObject*
    {
        return ObjectManager::createObject<Light>(*desc.light);
    }, type);
}

// -------------------------------------------------------------------
// オブジェクトの生成関数を登録
// -------------------------------------------------------------------
void SceneBuilder::registerFactory(const WString& typeName, bool requiresModel, Factory factory,
    std::optional<LightType> lightType, bool isCamera)
{
    if(mFactories.find(typeName) != mFactories.end())
    {
        DEBUGBREAK(L"エラー:すでに同じ名前の型が登録されています");
        return;
    }

    FactoryEntry entry;
    entry.create         = std::move(factory);
    entry.requiresModel  = requiresModel;
    entry.lightType      = lightType;
    entry.isCamera       = isCamera;
    mFactories[typeName] = std::move(entry);
}

// -------------------------------------------------------------------
// JSONの解析
// -------------------------------------------------------------------
FlightSettings SceneBuilder::parse(const std::string& jsonText, std::vector<SceneObjectDesc>& out)
{
    const json root = json::parse(jsonText, nullptr, true, true);

    if(!root.is_object() || !root.contains("objects") || !root["objects"].is_array())
    {
        throw std::runtime_error("ルートに \"objects\" の配列が必要です");
    }

    const auto flight = readFlightSettings(root);
    bool hasPlayer = false;
    std::unordered_set<WString> characterIds;
    UINT lightCount     = 0;
    const json& objects = root["objects"];

    for(size_t i = 0; i < objects.size(); ++i)
    {
        try
        {
            const json& object = objects[i];
            if(!object.is_object() || !object.contains("type") || !object["type"].is_string())
            {
                throw std::runtime_error("type(文字列)が必要です");
            }

            const std::string typeName = object["type"].get<std::string>();
            SceneObjectDesc d;
            d.type = typeName == "SkinnedModel" ? L"Character" : utf8ToWide(typeName);

            if(d.type == L"Character")
            {
                parseCharacter(object, d, characterIds, hasPlayer);
            }

            // 生成関数の取得
            auto factory = mFactories.find(d.type);
            if(factory == mFactories.end())
            {
                throw std::runtime_error("登録されていない type です: " + typeName);
            }

            if(factory->second.lightType)
            {
                if(++lightCount > LightBuffer::MAX_LIGHTS)
                {
                    throw std::runtime_error("光源数の上限を超えています");
                }

                d.light.emplace(parseLight(object, *factory->second.lightType));
            }

            else if(!d.character)
            {
                if(factory->second.isCamera) d.camera.emplace();
                parseObject(object, d);
            }

            // model は、Model の派生(registerModel)では必須、それ以外では指定不可
            if(factory->second.requiresModel && !d.model)
            {
                throw std::runtime_error("この type には model の指定が必要です: " + typeName);
            }

            if(!factory->second.requiresModel && d.model)
            {
                throw std::runtime_error("この type には model を指定できません: " + typeName);
            }

            out.push_back(std::move(d));
        }
        catch(const std::exception& e)
        {
            throw std::runtime_error("objects[" + std::to_string(i) + "]: " + e.what());
        }
    }

    return flight;
}

// -------------------------------------------------------------------
// 読み込み
// -------------------------------------------------------------------
bool SceneBuilder::loadStartup(StartupSettings& settings)
{
    try
    {
        constexpr auto layout = L"Data/Json/Layout.json";
        if(settings.scene.empty())
        {
            std::ifstream file(std::filesystem::path(layout), std::ios::binary);
            if(!file) throw std::runtime_error("Layout.json が開けません");
            std::stringstream text;
            text << file.rdbuf();
            const json root = json::parse(text.str(), nullptr, true, true);
            settings.scene     = root.value("scene", std::string("layout"));
            settings.character = root.value("character", false);
            if(root.contains("characterShader")) settings.characterShader = shaderPath(root.at("characterShader"));
            if(settings.scene == "layout") return loadFromText(text.str());
        }

        if(settings.scene == "layout") return load(layout);
        if(settings.scene == "spacewars") return load(L"Data/Json/SpaceWars.json");
        if(settings.scene == "city") return load(L"Data/Json/FogCity.json");
        if(settings.scene == "effects") return load(L"Data/Json/Effects.json");
        if(settings.scene == "primitives") return load(L"Data/Json/Primitives.json");

        throw std::runtime_error("scene は layout, city, effects, primitives, spacewars から選んでください");
    }
    catch(const std::exception& e)
    {
        OutputDebugStringA(e.what());
        return false;
    }
}

// -------------------------------------------------------------------
// シーンファイルの読み込み
// -------------------------------------------------------------------
bool SceneBuilder::load(const WString& jsonPath)
{
    std::ifstream ifs(std::filesystem::path(jsonPath), std::ios::binary);
    if(!ifs.is_open())
    {
        DEBUGBREAK(L"エラー:シーンファイルが開けません(パスが存在しない可能性があります)");
        return false;
    }

    std::stringstream ss;
    ss << ifs.rdbuf();

    return loadFromText(ss.str());
}

// -------------------------------------------------------------------
// JSON文字列からシーンを生成
// -------------------------------------------------------------------
bool SceneBuilder::loadFromText(const std::string& jsonText)
{
    // ファクトリの途中で例外が発生しても今回の生成分を取り消せるようにする
    const size_t first = ObjectManager::getObjectCount();

    try
    {
        // 先に全部を検証する(記述の誤りがあれば、1つも生成しない)
        std::vector<SceneObjectDesc> descs;
        const auto flight = parse(jsonText, descs);

        // オブジェクトの生成
        for(size_t i = 0; i < descs.size(); ++i)
        {
            BaseObject* obj = mFactories.at(descs[i].type).create(descs[i]);
            if(obj == nullptr)
            {
                // モデルのファイルが無い・テクスチャやシェーダーの読み込みに失敗した、など
                throw std::runtime_error("objects[" + std::to_string(i) + "]: オブジェクトの生成に失敗しました(モデルやシェーダーの読み込みに失敗した可能性があります)");
            }

            if(descs[i].character)
            {
                ObjectManager::createObject<Character>(*static_cast<Model*>(obj), *descs[i].character);
            }
        }

        // 全オブジェクトの生成後にシーンの境界を反映する
        mFlightSettings = flight;
    }
    catch(const std::exception& error)
    {
        ObjectManager::rollback(first);
        OutputDebugStringA(error.what());
        return false;
    }
    catch(...)
    {
        ObjectManager::rollback(first);
        OutputDebugStringW(L"シーンの生成に失敗しました。");
        return false;
    }

    return true;
}
