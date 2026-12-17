#pragma once

#include "BaseObject.h"
#include "EffectSystem.h"

namespace Ark::Scene
{
    class EffectRenderer
    {
    public:

        void draw(const RenderContext& rc, const std::vector<Particle>& particles);

    private:

        bool setup();

        ComPtr<ID3D11VertexShader> mVS;
        ComPtr<ID3D11PixelShader> mPS;
        ComPtr<ID3D11InputLayout> mLayout;

        ComPtr<ID3D11Buffer> mInstances;
        ComPtr<ID3D11Buffer> mMatrices;

        ComPtr<ID3D11BlendState> mBlend;
        ComPtr<ID3D11DepthStencilState> mDepth;
    };
}
