#pragma once

#include "../Scene/BaseObject.h"

namespace Ark::Scene
{
    class Model;
}

namespace Ark::Display
{
    // シェーダーから参照できる単一サンプルの深度バッファ
    class DepthMap
    {
    public:

        bool render(const Scene::RenderContext& rc, const std::vector<Scene::Model*>& models,
            UINT width, UINT height, UINT slot, ID3D11RasterizerState* state = nullptr);

    private:

        bool setup(ID3D11Device* device, UINT width, UINT height);

        UINT mWidth  = 0;
        UINT mHeight = 0;

        ComPtr<ID3D11DepthStencilView> mDepth;
        ComPtr<ID3D11ShaderResourceView> mView;
    };
}
