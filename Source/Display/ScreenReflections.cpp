#include "../Display.h"
#include "../Device.h"

using Ark::Device::DirectXManager;

namespace
{
    constexpr DXGI_FORMAT FORMAT = DXGI_FORMAT_R16G16B16A16_FLOAT;
}

// -------------------------------------------------------------------
// スクリーンスペース反射の初期化
// -------------------------------------------------------------------
bool ScreenReflections::setup(const RenderTarget& scene)
{
    cleanup();

    auto device          = DirectXManager::getDevice();
    const auto& viewport = scene.getViewPort();
    const auto create    = [&](Surface& surface, UINT count)
    {
        D3D11_TEXTURE2D_DESC desc = {};
        desc.Width     = static_cast<UINT>(viewport.Width);
        desc.Height    = static_cast<UINT>(viewport.Height);
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format    = FORMAT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        if(FAILED(device->CreateTexture2D(&desc, nullptr, surface.texture.GetAddressOf())) ||
           FAILED(device->CreateShaderResourceView(surface.texture.Get(), nullptr, surface.view.GetAddressOf()))) return false;

        if(count > 1)
        {
            desc.SampleDesc.Count = count;
            desc.BindFlags        = D3D11_BIND_RENDER_TARGET;
            if(FAILED(device->CreateTexture2D(&desc, nullptr, surface.samples.GetAddressOf()))) return false;
        }

        auto* target = count > 1 ? surface.samples.Get() : surface.texture.Get();
        return SUCCEEDED(device->CreateRenderTargetView(target, nullptr, surface.target.GetAddressOf()));
    };

    ComPtr<ID3DBlob> code;
    if(FAILED(DirectXManager::compileShader(SHADER_PATH, "PS_Main", "ps_5_0", code.GetAddressOf())) ||
       FAILED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, mShader.GetAddressOf()))) return false;

    if(!create(mNormal, scene.getSampleCount()) || !create(mSpecular, scene.getSampleCount()) || !create(mResult, 1))
    {
        cleanup();
        return false;
    }

    return true;
}

// -------------------------------------------------------------------
// 不透明モデルの描画中だけ追加の出力先を使う
// -------------------------------------------------------------------
void ScreenReflections::begin(ID3D11DeviceContext* context)
{
    ComPtr<ID3D11RenderTargetView> color;
    ComPtr<ID3D11DepthStencilView> depth;
    context->OMGetRenderTargets(1, color.GetAddressOf(), depth.GetAddressOf());
    const float clear[4] = {};
    context->ClearRenderTargetView(mNormal.target.Get(), clear);
    context->ClearRenderTargetView(mSpecular.target.Get(), clear);
    ID3D11RenderTargetView* targets[] = {color.Get(), mNormal.target.Get(), mSpecular.target.Get()};
    context->OMSetRenderTargets(3, targets, depth.Get());
}

// -------------------------------------------------------------------
// 描画先の復元と反射用テクスチャの更新
// -------------------------------------------------------------------
void ScreenReflections::end(ID3D11DeviceContext* context)
{
    ComPtr<ID3D11RenderTargetView> color;
    ComPtr<ID3D11DepthStencilView> depth;
    context->OMGetRenderTargets(1, color.GetAddressOf(), depth.GetAddressOf());
    context->OMSetRenderTargets(1, color.GetAddressOf(), depth.Get());

    // 反射用の法線と鏡面反射成分を1サンプルに変換
    for(const Surface* surface : {&mNormal, &mSpecular})
    {
        if(surface->samples) context->ResolveSubresource(surface->texture.Get(), 0, surface->samples.Get(), 0, FORMAT);
    }
}

// -------------------------------------------------------------------
// 全画面三角形を使い、カメラ深度・照明定数・環境マップはモデル描画と共有する
// -------------------------------------------------------------------
ID3D11ShaderResourceView* ScreenReflections::composite(ID3D11DeviceContext* context, ID3D11ShaderResourceView* scene)
{
    DirectXManager::bindSceneSamplers(context);
    ID3D11ShaderResourceView* inputs[] = {scene, mNormal.view.Get(), mSpecular.view.Get()};
    context->PSSetShaderResources(9, 3, inputs);
    context->OMSetRenderTargets(1, mResult.target.GetAddressOf(), nullptr);
    context->PSSetShader(mShader.Get(), nullptr, 0);
    context->Draw(3, 0);
    context->OMSetRenderTargets(0, nullptr, nullptr);
    ID3D11ShaderResourceView* empty[3] = {};
    context->PSSetShaderResources(9, 3, empty);

    return mResult.view.Get();
}

// -------------------------------------------------------------------
// 反射用の描画先とシェーダーを解放
// -------------------------------------------------------------------
void ScreenReflections::cleanup(void)
{
    mNormal   = {};
    mSpecular = {};
    mResult   = {};
    mShader.Reset();
}
