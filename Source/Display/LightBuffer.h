#pragma once

#include "../Scene/Light.h"

namespace Ark::Scene
{
    class Camera;
}

namespace Ark
{
    namespace Display
    {
        struct ContactFlash;

        // モデル全体で共有するピクセルシェーダー用の光源定数
        class LightBuffer
        {
        public:

            LightBuffer(void) = delete;

            static constexpr UINT MAX_LIGHTS = 16; // Lighting.hlsli と一致させる

            struct ShadowLight
            {
                const Scene::Light* light = nullptr;
                UINT index         = 0; // 有効な光源だけを詰めた配列の添字
            };

            static bool bind(ID3D11DeviceContext* context, const std::vector<Scene::Light*>& lights, const Scene::Camera& camera, ShadowLight& shadow, bool useAO, const std::vector<ContactFlash>& flashes);

            // -------------------------------------------------------------------
            // 光源用の定数バッファの解放
            // -------------------------------------------------------------------
            static void cleanup(void)
            {
                mBuffer.Reset();
            }

        private:

            inline static ComPtr<ID3D11Buffer> mBuffer; // 光源用の定数バッファ
        };
    }
}
