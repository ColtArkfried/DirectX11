#include "../Scene.h"
#include "../Control.h"
#include "../Display.h"
#include "../Device.h"

// -------------------------------------------------------------------
// 深度テクスチャとビューの作成
// -------------------------------------------------------------------
bool DepthMap::setup(ID3D11Device* device, UINT width, UINT height)
{
    D3D11_TEXTURE2D_DESC texture = {};
    texture.Width     = width;
    texture.Height    = height;
    texture.MipLevels = texture.ArraySize = texture.SampleDesc.Count = 1;
    texture.Format    = DXGI_FORMAT_R32_TYPELESS;
    texture.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> map;
    if(FAILED(device->CreateTexture2D(&texture, nullptr, map.GetAddressOf()))) return false;

    D3D11_DEPTH_STENCIL_VIEW_DESC depth = {};
    depth.Format        = DXGI_FORMAT_D32_FLOAT;
    depth.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    if(FAILED(device->CreateDepthStencilView(map.Get(), &depth, mDepth.ReleaseAndGetAddressOf()))) return false;

    D3D11_SHADER_RESOURCE_VIEW_DESC view = {};
    view.Format              = DXGI_FORMAT_R32_FLOAT;
    view.ViewDimension       = D3D11_SRV_DIMENSION_TEXTURE2D;
    view.Texture2D.MipLevels = 1;
    if(FAILED(device->CreateShaderResourceView(map.Get(), &view, mView.ReleaseAndGetAddressOf()))) return false;

    mWidth  = width;
    mHeight = height;
    return true;
}

// -------------------------------------------------------------------
// 深度マップの描画
// -------------------------------------------------------------------
bool DepthMap::render(const RenderContext& rc, const std::vector<Model*>& models,
    UINT width, UINT height, UINT slot, ID3D11RasterizerState* state)
{
    auto* context                   = rc.pContext;
    ID3D11ShaderResourceView* empty = nullptr;
    context->PSSetShaderResources(slot, 1, &empty);

    // 深度マップの作成とリサイズ
    if(!mView || !mDepth || width != mWidth || height != mHeight)
    {
        if(!setup(Device::DirectXManager::getDevice().Get(), width, height))
        {
            mWidth = 0;
            DUMP(L"深度マップの生成に失敗しました");
            return false;
        }
    }

    // メイン描画の出力先とラスタライザーを退避する
    ComPtr<ID3D11RenderTargetView> target;
    ComPtr<ID3D11DepthStencilView> depth;
    ComPtr<ID3D11RasterizerState> raster;
    D3D11_VIEWPORT viewport = {};
    UINT count              = 1;
    context->OMGetRenderTargets(1, target.GetAddressOf(), depth.GetAddressOf());
    context->RSGetState(raster.GetAddressOf());
    context->RSGetViewports(&count, &viewport);

    const D3D11_VIEWPORT area = {0, 0, static_cast<float>(width), static_cast<float>(height), 0, 1};
    context->RSSetViewports(1, &area);
    context->RSSetState(state);
    context->OMSetRenderTargets(0, nullptr, mDepth.Get());
    context->ClearDepthStencilView(mDepth.Get(), D3D11_CLEAR_DEPTH, 1.0f, 0);

    for(Model* model : models)
    {
        if(model->getProcessFlag() && !model->getDeleteFlag()) model->drawDepth(rc);
    }

    // 描画先とビューポートの復元
    context->OMSetRenderTargets(1, target.GetAddressOf(), depth.Get());
    context->RSSetState(raster.Get());
    context->RSSetViewports(count, &viewport);

    context->PSSetShaderResources(slot, 1, mView.GetAddressOf());
    return true;
}
