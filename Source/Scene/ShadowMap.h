#pragma once

#include "LightBuffer.h"
#include "DepthMap.h"

namespace Ark::Scene
{
    class Model;

    // 平行光源または懐中電灯から見た深度を生成し、通常描画に渡す
    class ShadowMap
    {
    public:

        enum class Range
        {
            Wide,
            Near
        };

        void render(ID3D11DeviceContext* context, const std::vector<Model*>& models,
            const Camera& camera, const LightBuffer::ShadowLight& shadow, Range range);

        void renderFlashlight(ID3D11DeviceContext* context, const std::vector<Model*>& models,
            const Camera& camera);

    private:

        // ピクセルシェーダーの定数バッファ番号に対応
        enum class Pass : UINT
        {
            Wide = 3,
            Flashlight = 4,
            Near = 5
        };

        void renderLight(const RenderContext& rc, const std::vector<Model*>& models,
            Pass pass, UINT number, const XMFLOAT3& origin);

        bool setup(ID3D11Device* device, bool flashlight);

        DepthMap mMap;
        ComPtr<ID3D11SamplerState> mSampler;
        ComPtr<ID3D11RasterizerState> mRasterizer;
        ComPtr<ID3D11Buffer> mBuffer;
    };
}
