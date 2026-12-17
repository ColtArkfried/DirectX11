#pragma once

#include "Light.h"

namespace Ark
{
    namespace Scene
    {
        class Camera;
        struct ContactFlash;

        // モデル全体で共有するピクセルシェーダー用の光源定数
        class LightBuffer
        {
        public:

            static constexpr UINT MAX_LIGHTS = 16; // Lighting.hlsli と一致させる

            struct ShadowLight
            {
                const Light* light = nullptr;
                UINT index         = 0; // 有効な光源だけを詰めた配列の添字
            };

            bool bind(ID3D11DeviceContext* context, const std::vector<Light*>& lights, const Camera& camera, ShadowLight& shadow, bool useAO, const std::vector<ContactFlash>& flashes);

            // -------------------------------------------------------------------
            // 光源用の定数バッファの解放
            // -------------------------------------------------------------------
            void cleanup(void)
            {
                mBuffer.Reset();
            }

        private:

            ComPtr<ID3D11Buffer> mBuffer;
        };
    }
}
