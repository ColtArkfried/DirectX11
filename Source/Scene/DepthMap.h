#pragma once

#include "BaseObject.h"

namespace Ark::Scene
{
    class Model;

    // シェーダーから参照できる単一サンプルの深度バッファ
    class DepthMap
    {
    public:

        bool render(const RenderContext& rc, const std::vector<Model*>& models,
            UINT width, UINT height, UINT slot, ID3D11RasterizerState* state = nullptr);

    private:

        bool setup(ID3D11Device* device, UINT width, UINT height);

        UINT mWidth  = 0;
        UINT mHeight = 0;

        ComPtr<ID3D11DepthStencilView> mDepth;
        ComPtr<ID3D11ShaderResourceView> mView;
    };
}
