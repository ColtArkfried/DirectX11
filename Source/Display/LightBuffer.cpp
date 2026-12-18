#include "../Scene.h"
#include "../Control.h"
#include "../Display.h"
#include "../Device.h"

namespace
{
    // Lighting.hlsli の LightData と同じ順序で格納する
    struct LIGHT_DATA
    {
        XMFLOAT3 vector; // 平行光源は光源に向かう単位ベクトル、点光源は位置
        float range;     // 0 は平行光源
        XMFLOAT3 color;
        float intensity;
    };

    struct LIGHT_BUFFER
    {
        UINT count;
        UINT useDefault;
        UINT useAO;
        UINT diffuseOnlyMask; // 各光源の拡散光限定フラグ
        XMFLOAT3 eye;
        float fogStart;
        XMFLOAT3 fogColor;
        float fogDensity;
        XMFLOAT3 forward;
        float flashlightRange;
        float flashlightIntensity;
        XMFLOAT3 lampOrigin;
        XMFLOAT4X4 view;
        XMFLOAT4 projection;
        LIGHT_DATA lights[LightBuffer::MAX_LIGHTS];
    };

    static_assert(LightBuffer::MAX_LIGHTS <= 32);
    static_assert(sizeof(LIGHT_DATA) == 32);
    static_assert(sizeof(LIGHT_BUFFER) == 160 + 32 * LightBuffer::MAX_LIGHTS);
}

// -------------------------------------------------------------------
// 描画ごとに有効な光源をまとめて転送する
// -------------------------------------------------------------------
bool LightBuffer::bind(ID3D11DeviceContext* context, const std::vector<Light*>& lights, const Camera& camera, ShadowLight& shadow, bool useAO, const std::vector<ContactFlash>& flashes)
{
    shadow = {};
    if(!mBuffer && !Device::DirectXManager::createBuffer(nullptr, sizeof(LIGHT_BUFFER),
        D3D11_BIND_CONSTANT_BUFFER, mBuffer.GetAddressOf()))
    {
        DEBUGBREAK(L"エラー:光源用の定数バッファを作成できません");
        return false;
    }

    LIGHT_BUFFER data = {};
    data.useDefault = lights.empty();
    const auto& settings = camera.getSettings();
    data.eye   = camera.getPosition();
    data.useAO = useAO;
    XMStoreFloat4x4(&data.view, XMMatrixTranspose(camera.getViewMatrix()));

    XMFLOAT4X4 projection;
    XMStoreFloat4x4(&projection, camera.getProjectionMatrix());
    data.projection = {projection._11, projection._22, projection._33, projection._43};

    // ライトの影を生成できない場合も照射位置と向きを保つ
    data.forward    = camera.getForward();
    data.lampOrigin = data.eye;
    if(camera.getFlashlightPose(data.lampOrigin, data.forward))
    {
        XMStoreFloat3(&data.forward, XMVector3Normalize(XMLoadFloat3(&data.forward)));
    }

    data.fogStart   = settings.fogStart;
    data.fogColor   = settings.backgroundColor();
    data.fogDensity = settings.fogDensity;

    data.flashlightRange     = camera.isFlashlightOn() ? settings.flashlightRange : 0.0f;
    data.flashlightIntensity = settings.flashlightIntensity;

    // 有効な光源の設定
    for(const Light* light : lights)
    {
        if(!light->getProcessFlag() || light->getDeleteFlag()) continue;
        if(data.count == MAX_LIGHTS) break;

        if(light->isDiffuseOnly()) data.diffuseOnlyMask |= 1u << data.count;
        LIGHT_DATA& entry = data.lights[data.count++];
        entry.color     = light->getColor();
        entry.intensity = light->getIntensity();

        if(light->getLightType() == LightType::ePoint)
        {
            entry.vector = light->getPosition();
            entry.range  = light->getRange();
        }
        else
        {
            if(!shadow.light && entry.intensity > 0.0f)
            {
                shadow = {light, data.count - 1};
            }

            const XMFLOAT3& dir = light->getDirection();
            entry.vector = {-dir.x, -dir.y, -dir.z};
        }
    }

    // 光源の空き枠に新しい閃光から追加
    for(auto it = flashes.rbegin(); it != flashes.rend() && data.count < MAX_LIGHTS; ++it)
    {
        LIGHT_DATA& entry = data.lights[data.count++];
        entry.vector    = it->position;
        entry.range     = 3.5f;
        entry.color     = {1.0f, 0.24f, 0.025f};
        entry.intensity = 5.0f * it->strength * it->strength;
    }

    context->UpdateSubresource(mBuffer.Get(), 0, nullptr, &data, 0, 0);
    context->PSSetConstantBuffers(2, 1, mBuffer.GetAddressOf());
    return true;
}
