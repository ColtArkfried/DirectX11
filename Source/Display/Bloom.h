#pragma once

#include "RenderTarget.h"

namespace Ark::Display
{
    // HDRの高輝度部分を縮小してぼかし、バックバッファに合成する
    class Bloom
    {
    public:
        bool setup(IDXGISwapChain* swapChain, RenderTarget& scene);
        void composite(bool enabled, bool useReflections) const;

    private:

        static constexpr const wchar_t* SHADER_PATH = L"Shader/Bloom.hlsl";

        struct Surface
        {
            ComPtr<ID3D11RenderTargetView> target;
            ComPtr<ID3D11ShaderResourceView> view;
        };

        ComPtr<ID3D11RenderTargetView> mBackBuffer;
        ComPtr<ID3D11ShaderResourceView> mScene;
        Surface mBlur[2]; // 縦横のぼかしで交互に使用

        ComPtr<ID3D11VertexShader> mVertex;
        ComPtr<ID3D11PixelShader> mExtract;
        ComPtr<ID3D11PixelShader> mHorizontal;
        ComPtr<ID3D11PixelShader> mVertical;
        ComPtr<ID3D11PixelShader> mCombine;
        ComPtr<ID3D11PixelShader> mCopy;

        ComPtr<ID3D11SamplerState> mSampler;

        D3D11_VIEWPORT mFull  = {};
        D3D11_VIEWPORT mSmall = {};
    };
}
