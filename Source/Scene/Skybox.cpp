#include "../Common.h"
#include "../Device.h"
#include "Skybox.h"

#include <cstdint>
#include <filesystem>
#include <utility>

using namespace Scene;

Skybox::Skybox(void)
{
    setType(ObjectType::eSkybox);
}

Skybox::~Skybox(void)
{
}

void Skybox::update(void)
{
    // 天球は動かない(カメラへの追従は、draw で View 行列の平行移動を除いて行う)
}

void Skybox::setup(void)
{
    ComPtr<ID3D11Device> device = DirectXManager::getDevice();
    if(device == nullptr)
    {
        DEBUGBREAK(L"エラー:DirectXデバイスの取得に失敗しました");
        return;
    }

    // 立方体の頂点データ。カリングを無効にして内側から描画する。
    const Skybox::VERTEX vertices[] =
    {
        {{-1.0f, -1.0f, -1.0f}},{{-1.0f,  1.0f, -1.0f}},
        {{1.0f,  1.0f, -1.0f}},{{1.0f, -1.0f, -1.0f}},
        {{-1.0f, -1.0f,  1.0f}},{{-1.0f,  1.0f,  1.0f}},
        {{1.0f,  1.0f,  1.0f}},{{1.0f, -1.0f,  1.0f}}
    };

    const uint32_t indices[] =
    {
        0, 1, 2, 0, 2, 3, // -Z
        4, 6, 5, 4, 7, 6, // +Z
        4, 5, 1, 4, 1, 0, // -X
        3, 2, 6, 3, 6, 7, // +X
        1, 5, 6, 1, 6, 2, // +Y
        4, 0, 3, 4, 3, 7  // -Y
    };

    if(!DirectXManager::createBuffer(vertices, sizeof(vertices), D3D11_BIND_VERTEX_BUFFER,
        mVertexBuffer.ReleaseAndGetAddressOf()))
    {
        DEBUGBREAK(L"エラー:スカイボックスの頂点バッファ作成に失敗しました");
        cleanup();
        return;
    }

    if(!DirectXManager::createBuffer(indices, sizeof(indices), D3D11_BIND_INDEX_BUFFER,
        mIndexBuffer.ReleaseAndGetAddressOf()))
    {
        DEBUGBREAK(L"エラー:スカイボックスのインデックスバッファ作成に失敗しました");
        cleanup();
        return;
    }

    if(!DirectXManager::createConstantBuffer(mConstantBuffer.ReleaseAndGetAddressOf()))
    {
        DEBUGBREAK(L"エラー:スカイボックスの定数バッファ作成に失敗しました");
        cleanup();
        return;
    }

    mShader = ResourceCache::acquireShader<Skybox>();
    if(!mShader)
    {
        cleanup();
        return;
    }

    // テクスチャ名が指定済みなら読み込む(未指定なら、後の setTextureName で読み込む)
    if(!mTextureName.empty() && !loadTexture(mTextureName))
    {
        cleanup();
        return;
    }

    D3D11_DEPTH_STENCIL_DESC depthDesc = {};
    depthDesc.DepthEnable = TRUE;
    depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    depthDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;

    if(FAILED(device->CreateDepthStencilState(&depthDesc, mDepthState.GetAddressOf())))
    {
        DEBUGBREAK(L"エラー:スカイボックスの深度ステート作成に失敗しました");
        cleanup();
        return;
    }

    D3D11_RASTERIZER_DESC rasterDesc = {};
    rasterDesc.FillMode = D3D11_FILL_SOLID;
    rasterDesc.CullMode = D3D11_CULL_NONE;
    rasterDesc.DepthClipEnable = TRUE;

    if(FAILED(device->CreateRasterizerState(&rasterDesc, mRasterizerState.GetAddressOf())))
    {
        DEBUGBREAK(L"エラー:スカイボックスのラスタライザーステート作成に失敗しました");
        cleanup();
        return;
    }

    mIsSetup = true;
}

// テクスチャ名の設定(setup の前後どちらでもよい)
bool Skybox::setTextureName(const WString& name)
{
    if(name.empty())
    {
        DEBUGBREAK(L"エラー:スカイボックスのテクスチャ名が空です");
        return false;
    }

    // 初期化済みなら画像の取得に成功してから名前を更新する
    if(mIsSetup && !loadTexture(name))
    {
        return false;
    }

    mTextureName = name;
    return true;
}

bool Skybox::loadTexture(const WString& name)
{
    const std::filesystem::path assetRoot = std::filesystem::path(L"Data\\Assets\\Skybox");
    const std::filesystem::path texturePath = assetRoot / L"texture" / name;

    // 成功してから差し替える(失敗した時に、表示中のテクスチャを失わないため)
    TexturePtr texture = ResourceCache::acquireCubeTexture(texturePath.wstring());
    if(!texture)
    {
        DEBUGBREAK(L"エラー:スカイボックスのキューブマップ読み込みに失敗しました");
        return false;
    }

    mTexture = std::move(texture);
    return true;
}

void Skybox::draw(const RenderContext& rc)
{
    if(!mVertexBuffer || !mIndexBuffer || !mConstantBuffer || !mTexture ||
       !mShader) return;

    ID3D11DeviceContext* context = rc.pContext;
    if(context == nullptr) return;

    // View行列の平行移動を除き、カメラの位置に天球を追従させる。
    XMFLOAT4X4 viewData;
    XMStoreFloat4x4(&viewData, rc.viewMatrix);
    viewData._41 = 0.0f;
    viewData._42 = 0.0f;
    viewData._43 = 0.0f;

    DirectXManager::CONSTANT_BUFFER cbData = {};
    XMStoreFloat4x4(&cbData.world, XMMatrixIdentity());
    XMStoreFloat4x4(&cbData.view, XMMatrixTranspose(XMLoadFloat4x4(&viewData)));
    XMStoreFloat4x4(&cbData.projection, XMMatrixTranspose(rc.projectionMatrix));

    context->UpdateSubresource(mConstantBuffer.Get(), 0, nullptr, &cbData, 0, 0);
    context->VSSetConstantBuffers(0, 1, mConstantBuffer.GetAddressOf());

    context->VSSetShader(mShader->pVS.Get(), nullptr, 0);
    context->PSSetShader(mShader->pPS.Get(), nullptr, 0);
    context->IASetInputLayout(mShader->pLayout.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    const UINT stride = sizeof(Skybox::VERTEX);
    const UINT offset = 0;
    context->IASetVertexBuffers(0, 1, mVertexBuffer.GetAddressOf(), &stride, &offset);
    context->IASetIndexBuffer(mIndexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);

    ComPtr<ID3D11SamplerState> sampler = DirectXManager::getSamplerState();
    context->PSSetSamplers(0, 1, sampler.GetAddressOf());

    ID3D11ShaderResourceView* texture = mTexture->pView.Get();
    context->PSSetShaderResources(0, 1, &texture);

    // 深度・ラスタライザーステートを一時的に切り替える。
    ComPtr<ID3D11DepthStencilState> oldDepthState;
    UINT oldStencilRef = 0;
    context->OMGetDepthStencilState(oldDepthState.GetAddressOf(), &oldStencilRef);

    ComPtr<ID3D11RasterizerState> oldRasterizerState;
    context->RSGetState(oldRasterizerState.GetAddressOf());

    context->OMSetDepthStencilState(mDepthState.Get(), 0);
    context->RSSetState(mRasterizerState.Get());

    context->DrawIndexed(36, 0, 0);
    rc.triangles += 12;

    // SRVのバインドを解除し、後続処理への影響を防ぐ。
    ID3D11ShaderResourceView* nullTexture = nullptr;
    context->PSSetShaderResources(0, 1, &nullTexture);

    context->OMSetDepthStencilState(oldDepthState.Get(), oldStencilRef);
    context->RSSetState(oldRasterizerState.Get());
}
void Skybox::cleanup(void)
{
    mIsSetup = false;
    mVertexBuffer.Reset();
    mIndexBuffer.Reset();
    mConstantBuffer.Reset();
    mTexture.reset();
    mShader.reset();
    mDepthState.Reset();
    mRasterizerState.Reset();
}
