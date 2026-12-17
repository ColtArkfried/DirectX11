#pragma once

#include "../Common.h"
#include <d3d11.h>

namespace Ark
{
    namespace Display
    {
        // 描画先ごとにカラー、深度、ビューポートとMSAAを管理する
        class RenderTarget
        {
        public:

            RenderTarget(void) = default;
            RenderTarget(const RenderTarget&) = delete;
            RenderTarget& operator=(const RenderTarget&) = delete;

            bool setupBackBuffer(IDXGISwapChain* swapChain, UINT maxSamples = 4);

            // 出力先には等倍の2Dテクスチャを指定する。maxSamples は 1、2、4、8 などの2の累乗
            bool setup(ID3D11Texture2D* output, UINT maxSamples = 4);
            void cleanup(void);

            // begin で描画先を設定してクリアし、end で出力先に描画結果を確定する
            void begin(const float (&clearColor)[4]) const;
            void end(void) const;

            UINT getSampleCount(void) const { return mSampleCount; }
            const D3D11_VIEWPORT& getViewPort(void) const { return mViewport; }
            ComPtr<ID3D11RenderTargetView> getRenderTargetView(void) const { return mRenderTargetView; }
            ComPtr<ID3D11DepthStencilView> getDepthStencilView(void) const { return mDepthStencilView; }

        private:

            bool tryCreateViews(ID3D11Device* device, ID3D11Texture2D* output,
                const D3D11_TEXTURE2D_DESC& outputDesc, UINT sampleCount);

            ComPtr<ID3D11DeviceContext>    mContext;
            ComPtr<ID3D11Texture2D>        mOutput;     // バックバッファまたは指定されたテクスチャ
            ComPtr<ID3D11Texture2D>        mMsaaTarget; // 等倍時は未使用

            ComPtr<ID3D11RenderTargetView> mRenderTargetView;
            ComPtr<ID3D11DepthStencilView> mDepthStencilView;

            D3D11_VIEWPORT mViewport    = {};
            DXGI_FORMAT    mFormat      = DXGI_FORMAT_UNKNOWN;
            UINT           mSampleCount = 0;
        };
    }
}
