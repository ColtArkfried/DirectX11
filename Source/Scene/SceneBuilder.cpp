#include "../Common.h"
#include "SceneBuilder.h"
#include "LightBuffer.h"

#include <nlohmann/json.hpp>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

using namespace Scene;
using json = nlohmann::json;

namespace
{
    // UTF-8 の文字列を WString に変換する
    WString utf8ToWide(const std::string& s)
    {
        return std::filesystem::path(
            std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size())).wstring();
    }

    // "key": [x, y, z] を読む。キー自体が無ければ std::nullopt
    std::optional<XMFLOAT3> readVec3(const json& obj, const char* key)
    {
        auto it = obj.find(key);
        if(it == obj.end()) return std::nullopt;

        if(!it->is_array() || it->size() != 3)
        {
            throw std::runtime_error(std::string(key) + " は [x, y, z] の形で指定してください");
        }
        for(const json& v : *it)
        {
            if(!v.is_number())
            {
                throw std::runtime_error(std::string(key) + " の要素は数値で指定してください");
            }
        }

        return XMFLOAT3((*it)[0].get<float>(), (*it)[1].get<float>(), (*it)[2].get<float>());
    }

    // 光源専用の項目を検証する。平行光源は向き、点光源は位置と範囲を使う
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

    // JSONのオブジェクト1つ分を読む
    void parseObject(const json& o, SceneObjectDesc& d)
    {
        // 書き間違い(positon など)を見逃さないよう、知らないキーはエラーにする
        for(auto it = o.begin(); it != o.end(); ++it)
        {
            const std::string& k = it.key();
            if(d.camera)
            {
                if(k == "lookAt" || k == "fogColor") continue;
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
            if(o.contains("model") && k == "cameraIgnore")
            {
                if(!it->is_boolean()) throw std::runtime_error("cameraIgnore は真偽値で指定してください");
                d.cameraIgnore = it->get<bool>();
                continue;
            }
            if(o.contains("model") && k == "baseColor")
            {
                auto color = *readVec3(o, "baseColor");
                for(float value : {color.x, color.y, color.z})
                {
                    if(!(value >= 0 && value <= 1)) throw std::runtime_error("baseColor は0～1のRGBで指定してください");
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
            const XMFLOAT3 eye = d.position.value_or(XMFLOAT3(0, 2, -10));
            const XMFLOAT3 target = d.lookAt.value_or(XMFLOAT3(0, 1, 0));
            const XMVECTOR dir = XMLoadFloat3(&target) - XMLoadFloat3(&eye);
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
}

//-------------------------------------------------------------------
// 型の登録
void SceneBuilder::registerLight(const WString& typeName, LightType type)
{
    registerFactory(typeName, false, [](const SceneObjectDesc& desc) -> BaseObject*
    {
        return ObjectManager::createObject<Light>(*desc.light);
    }, type);
}

void SceneBuilder::registerFactory(const WString& typeName, bool requiresModel, Factory factory,
    std::optional<LightType> lightType, bool isCamera)
{
    if(mFactories.find(typeName) != mFactories.end())
    {
        DEBUGBREAK(L"エラー:すでに同じ名前の型が登録されています");
        return;
    }

    FactoryEntry entry;
    entry.create = std::move(factory);
    entry.requiresModel = requiresModel;
    entry.lightType = lightType;
    entry.isCamera = isCamera;
    mFactories[typeName] = std::move(entry);
}

//-------------------------------------------------------------------
// JSONの解析
void SceneBuilder::parse(const std::string& jsonText, std::vector<SceneObjectDesc>& out)
{
    const json root = json::parse(jsonText, nullptr, true, true);

    if(!root.is_object() || !root.contains("objects") || !root["objects"].is_array())
    {
        throw std::runtime_error("ルートに \"objects\" の配列が必要です");
    }

    UINT lightCount = 0;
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
            d.type = utf8ToWide(typeName);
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
            else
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
}

//-------------------------------------------------------------------
// 読み込み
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

bool SceneBuilder::loadFromText(const std::string& jsonText)
{
    // 生成済みのオブジェクト(途中で失敗した時に取り消すために覚えておく)
    std::vector<BaseObject*> created;

    try
    {
        // 先に全部を検証する(記述の誤りがあれば、1つも生成しない)
        std::vector<SceneObjectDesc> descs;
        parse(jsonText, descs);

        for(size_t i = 0; i < descs.size(); ++i)
        {
            BaseObject* obj = mFactories.at(descs[i].type).create(descs[i]);
            if(obj == nullptr)
            {
                // モデルのファイルが無い・テクスチャやシェーダーの読み込みに失敗した、など
                throw std::runtime_error("objects[" + std::to_string(i) + "]: オブジェクトの生成に失敗しました(モデルやシェーダーの読み込みに失敗した可能性があります)");
            }
            created.push_back(obj);
        }
    }
    catch(const std::exception& e)
    {
        // 生成済みのものは削除フラグを立てる(次の ObjectManager::removeGarbage で破棄される)
        for(BaseObject* obj : created)
        {
            obj->deleteObject();
        }

        // デバッグ時にメッセージを出す
        DEBUGBREAK(Utility::toDebugText(e.what()).c_str());
        return false;
    }

    return true;
}
