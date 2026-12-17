#include "../Display.h"
#include "../Device.h"

using Ark::Device::DirectXManager;

// -------------------------------------------------------------------
// ブルーム用の描画先とシェーダーの作成
// -------------------------------------------------------------------
bool Bloom::setup(IDXGISwapChain* swapChain, RenderTarget& scene)
{
    auto device = DirectXManager::getDevice();
    ComPtr<ID3D11Texture2D> output;
    if(FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(output.GetAddressOf()))) ||
       FAILED(device->CreateRenderTargetView(output.Get(), nullptr, mBackBuffer.GetAddressOf()))) return false;

    // 輝度が1を超えるのでHDRで描画
    D3D11_TEXTURE2D_DESC desc = {};
    output->GetDesc(&desc);
    desc.Format    = DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    desc.MiscFlags = 0;
    ComPtr<ID3D11Texture2D> hdr;
    if(FAILED(device->CreateTexture2D(&desc, nullptr, hdr.GetAddressOf())) ||
       FAILED(device->CreateShaderResourceView(hdr.Get(), nullptr, mScene.GetAddressOf()))) return false;

    // ぼかし用の描画サイズ(縦横1/4)
    desc.Width  = (desc.Width + 3) / 4;
    desc.Height = (desc.Height + 3) / 4;
    mSmall      = {0, 0, static_cast<float>(desc.Width), static_cast<float>(desc.Height), 0, 1};

    for(auto& surface : mBlur)
    {
        ComPtr<ID3D11Texture2D> texture;
        if(FAILED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf())) ||
           FAILED(device->CreateRenderTargetView(texture.Get(), nullptr, surface.target.GetAddressOf())) ||
           FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, surface.view.GetAddressOf()))) return false;
    }

    D3D11_SAMPLER_DESC sampler = {};
    sampler.Filter         = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU       = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
    if(FAILED(device->CreateSamplerState(&sampler, mSampler.GetAddressOf()))) return false;

    const WString path = L"Shader/Bloom.hlsl";
    ComPtr<ID3DBlob> vs;
    if(FAILED(DirectXManager::compileShader(path, "VS_Main", "vs_5_0", vs.GetAddressOf())) ||
       FAILED(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, mVertex.GetAddressOf()))) return false;

    const auto compile = [&](const char* entry, ComPtr<ID3D11PixelShader>& shader)
    {
        ComPtr<ID3DBlob> ps;
        return SUCCEEDED(DirectXManager::compileShader(path, entry, "ps_5_0", ps.GetAddressOf())) &&
            SUCCEEDED(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, shader.GetAddressOf()));
    };
    if(!compile("Extract", mExtract) || !compile("Horizontal", mHorizontal) ||
       !compile("Vertical", mVertical) || !compile("Combine", mCombine) ||
       !compile("CopyScene", mCopy) || !scene.setup(hdr.Get())) return false;
    mFull = scene.getViewPort();

    return true;
}

// -------------------------------------------------------------------
// ブルームの合成
// -------------------------------------------------------------------
void Bloom::composite(bool enabled, const ScreenReflections* reflections) const
{
    auto context = DirectXManager::getContext();
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(mVertex.Get(), nullptr, 0);
    context->RSSetViewports(1, &mFull);

    // スクリーンスペース反射の合成
    auto* scene = reflections ? reflections->composite(context.Get(), mScene.Get()) : mScene.Get();
    context->PSSetSamplers(0, 1, mSampler.GetAddressOf());

    // 次のパスで入力を描画先として再利用できるよう、読み書きのバインドを解除する
    const auto draw = [&](ID3D11RenderTargetView* target, ID3D11PixelShader* shader,
                          ID3D11ShaderResourceView* source, ID3D11ShaderResourceView* glow = nullptr)
    {
        ID3D11ShaderResourceView* inputs[] = {source, glow};
        context->OMSetRenderTargets(1, &target, nullptr);
        context->PSSetShaderResources(0, 2, inputs);
        context->PSSetShader(shader, nullptr, 0);
        context->Draw(3, 0);

        ID3D11ShaderResourceView* empty[2] = {};
        context->PSSetShaderResources(0, 2, empty);
        context->OMSetRenderTargets(0, nullptr, nullptr);
    };

    // 高輝度部分の抽出とぼかし(横→縦)
    if(enabled)
    {
        context->RSSetViewports(1, &mSmall);
        draw(mBlur[0].target.Get(), mExtract.Get(), scene);
        draw(mBlur[1].target.Get(), mHorizontal.Get(), mBlur[0].view.Get());
        draw(mBlur[0].target.Get(), mVertical.Get(), mBlur[1].view.Get());
    }

    // 元の解像度で合成
    context->RSSetViewports(1, &mFull);
    if(enabled) draw(mBackBuffer.Get(), mCombine.Get(), scene, mBlur[0].view.Get());
    else draw(mBackBuffer.Get(), mCopy.Get(), scene);
}
