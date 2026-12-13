#include "LightBuffer.h"
#include "Camera.h"
#include "../Device/DirectXManager.h"

using namespace Scene;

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
        UINT padding[2];
        XMFLOAT3 eye;
        float fogStart;
        XMFLOAT3 fogColor;
        float fogDensity;
        XMFLOAT3 forward;
        float flashlightRange;
        float flashlightIntensity;
        float reserved[3];
        LIGHT_DATA lights[LightBuffer::MAX_LIGHTS];
    };

    static_assert(sizeof(LIGHT_DATA) == 32);
    static_assert(sizeof(LIGHT_BUFFER) == 80 + 32 * LightBuffer::MAX_LIGHTS);
}

// 描画ごとに有効な光源をまとめて転送する
bool LightBuffer::bind(ID3D11DeviceContext* context, const std::vector<Light*>& lights, const Camera& camera)
{
    if(!mBuffer && !Device::DirectXManager::createBuffer(nullptr, sizeof(LIGHT_BUFFER),
        D3D11_BIND_CONSTANT_BUFFER, mBuffer.GetAddressOf()))
    {
        DEBUGBREAK(L"エラー:光源用の定数バッファを作成できません");
        return false;
    }

    LIGHT_BUFFER data = {};
    data.useDefault = lights.empty();
    const auto& settings = camera.getSettings();
    data.eye = camera.getPosition();
    data.forward = camera.getForward();
    data.fogStart = settings.fogStart;
    data.fogColor = settings.fogColor;
    data.fogDensity = settings.fogDensity;
    data.flashlightRange = camera.isFlashlightOn() ? settings.flashlightRange : 0.0f;
    data.flashlightIntensity = settings.flashlightIntensity;

    for(const Light* light : lights)
    {
        if(!light->getProcessFlag() || light->getDeleteFlag()) continue;
        if(data.count == MAX_LIGHTS) break;

        LIGHT_DATA& entry = data.lights[data.count++];
        entry.color = light->getColor();
        entry.intensity = light->getIntensity();
        if(light->getLightType() == LightType::ePoint)
        {
            entry.vector = light->getPosition();
            entry.range = light->getRange();
        }
        else
        {
            const XMFLOAT3& dir = light->getDirection();
            entry.vector = {-dir.x, -dir.y, -dir.z};
        }
    }

    context->UpdateSubresource(mBuffer.Get(), 0, nullptr, &data, 0, 0);
    context->PSSetConstantBuffers(2, 1, mBuffer.GetAddressOf());
    return true;
}
