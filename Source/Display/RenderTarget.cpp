#include "../Display.h"

#include <utility>

// -------------------------------------------------------------------
// スワップチェーンのバックバッファを出力先にする
// -------------------------------------------------------------------
bool RenderTarget::setupBackBuffer(IDXGISwapChain* swapChain, UINT maxSamples)
{
    ComPtr<ID3D11Texture2D> buffer;
    if(!swapChain || FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(buffer.GetAddressOf()))))
    {
        return false;
    }

    return setup(buffer.Get(), maxSamples);
}

// -------------------------------------------------------------------
// 出力先と同じデバイス、解像度、フォーマットで描画する
// -------------------------------------------------------------------
bool RenderTarget::setup(ID3D11Texture2D* output, UINT maxSamples)
{
    if(!output || !maxSamples || maxSamples > D3D11_MAX_MULTISAMPLE_SAMPLE_COUNT ||
       (maxSamples & (maxSamples - 1)) != 0)
    {
        return false;
    }

    D3D11_TEXTURE2D_DESC desc = {};
    output->GetDesc(&desc);

    if(desc.SampleDesc.Count != 1 || desc.ArraySize != 1 || !(desc.BindFlags & D3D11_BIND_RENDER_TARGET))
    {
        return false;
    }

    ComPtr<ID3D11Device> device;
    output->GetDevice(device.GetAddressOf());

    // カラーと深度の両方を作成できるまで倍率を下げる
    for(UINT count = maxSamples; count > 0; count /= 2)
    {
        if(tryCreateViews(device.Get(), output, desc, count))
        {
            device->GetImmediateContext(mContext.ReleaseAndGetAddressOf());
            mOutput      = output;
            mFormat      = desc.Format;
            mSampleCount = count;
            mViewport    = {0.0f, 0.0f, static_cast<float>(desc.Width), static_cast<float>(desc.Height), 0.0f, 1.0f};
            DUMP(L"MSAA: %ux", count);

            return true;
        }
    }

    return false;
}

// -------------------------------------------------------------------
// カラーと深度を同じサンプル数で作成する
// -------------------------------------------------------------------
bool RenderTarget::tryCreateViews(ID3D11Device* device, ID3D11Texture2D* output,
    const D3D11_TEXTURE2D_DESC& outputDesc, UINT sampleCount)
{
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width              = outputDesc.Width;
    desc.Height             = outputDesc.Height;
    desc.MipLevels          = 1;
    desc.ArraySize          = 1;
    desc.SampleDesc.Count   = sampleCount;
    desc.SampleDesc.Quality = 0;
    desc.Usage              = D3D11_USAGE_DEFAULT;

    constexpr DXGI_FORMAT DEPTH_FORMAT = DXGI_FORMAT_D24_UNORM_S8_UINT;
    ComPtr<ID3D11Texture2D> color;

    // カラーと深度のMSAA対応状況を確認
    if(sampleCount > 1)
    {
        UINT support = 0;
        UINT levels  = 0;
        if(FAILED(device->CheckFormatSupport(outputDesc.Format, &support)) ||
           !(support & D3D11_FORMAT_SUPPORT_MULTISAMPLE_RESOLVE) ||
           FAILED(device->CheckMultisampleQualityLevels(outputDesc.Format, sampleCount, &levels)) || !levels ||
           FAILED(device->CheckMultisampleQualityLevels(DEPTH_FORMAT, sampleCount, &levels)) || !levels)
        {
            return false;
        }

        desc.Format    = outputDesc.Format;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET;
        if(FAILED(device->CreateTexture2D(&desc, nullptr, color.GetAddressOf())))
        {
            return false;
        }
    }

    // 等倍ならバックバッファに直接描画する。ビューの種類はテクスチャから自動選択する
    ComPtr<ID3D11RenderTargetView> rtv;
    ID3D11Texture2D* target = color ? color.Get() : output;
    if(FAILED(device->CreateRenderTargetView(target, nullptr, rtv.GetAddressOf())))
    {
        return false;
    }

    desc.Format    = DEPTH_FORMAT;
    desc.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ComPtr<ID3D11Texture2D> depth;
    ComPtr<ID3D11DepthStencilView> dsv;
    if(FAILED(device->CreateTexture2D(&desc, nullptr, depth.GetAddressOf())) ||
       FAILED(device->CreateDepthStencilView(depth.Get(), nullptr, dsv.GetAddressOf())))
    {
        return false;
    }

    // 両方のビューが揃った時点で描画先を確定する
    mMsaaTarget       = std::move(color);
    mRenderTargetView = std::move(rtv);
    mDepthStencilView = std::move(dsv);
    return true;
}

// -------------------------------------------------------------------
// 描画先を切り替えるたびにビューポートも設定する
// -------------------------------------------------------------------
void RenderTarget::begin(const float (&clearColor)[4]) const
{
    mContext->RSSetViewports(1, &mViewport);
    mContext->OMSetRenderTargets(1, mRenderTargetView.GetAddressOf(), mDepthStencilView.Get());
    mContext->ClearRenderTargetView(mRenderTargetView.Get(), clearColor);
    mContext->ClearDepthStencilView(mDepthStencilView.Get(),
        D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
}

// -------------------------------------------------------------------
// 描画先を解除し、MSAA使用時のみサンプルを統合する
// -------------------------------------------------------------------
void RenderTarget::end(void) const
{
    // 描画先の解除とMSAAの解決
    mContext->OMSetRenderTargets(0, nullptr, nullptr);
    if(mMsaaTarget)
    {
        mContext->ResolveSubresource(mOutput.Get(), 0, mMsaaTarget.Get(), 0, mFormat);
    }
}

// -------------------------------------------------------------------
// 描画先の解放
// -------------------------------------------------------------------
void RenderTarget::cleanup(void)
{
    mDepthStencilView.Reset();
    mRenderTargetView.Reset();
    mMsaaTarget.Reset();
    mOutput.Reset();
    mContext.Reset();
    mViewport    = {};
    mFormat      = DXGI_FORMAT_UNKNOWN;
    mSampleCount = 0;
}
