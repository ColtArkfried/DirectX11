#pragma once

#include "Light.h"

namespace Ark
{
    namespace Scene
    {
        class Camera;

        // モデル全体で共有するピクセルシェーダー用の光源定数
        class LightBuffer
        {
        public:

            static constexpr UINT MAX_LIGHTS = 16; // Lighting.hlsli と一致させる

            bool bind(ID3D11DeviceContext* context, const std::vector<Light*>& lights, const Camera& camera);
            void cleanup(void) { mBuffer.Reset(); }

        private:

            ComPtr<ID3D11Buffer> mBuffer;
        };
    }
}
