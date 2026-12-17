#include "../Scene.h"
#include "../Device.h"

using Device::DirectXManager;

namespace
{
    struct Instance
    {
        XMFLOAT4 center;
        XMFLOAT4 color;
        XMFLOAT4 motion; // 速度と光跡の秒数
    };

    struct Matrices
    {
        XMFLOAT4X4 view;
        XMFLOAT4X4 projection;
    };
}

// -------------------------------------------------------------------
// パーティクル描画用のリソース作成
// -------------------------------------------------------------------
bool EffectRenderer::setup()
{
    auto device = DirectXManager::getDevice();
    const D3D11_INPUT_ELEMENT_DESC layout[] =
    {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1}
    };
    if(!DirectXManager::createShader(L"Shader/Effect.hlsl", layout, _countof(layout),
        mVS.ReleaseAndGetAddressOf(), mPS.ReleaseAndGetAddressOf(), mLayout.ReleaseAndGetAddressOf())) return false;

    // パーティクル用の動的バッファ作成
    D3D11_BUFFER_DESC buffer = {};
    buffer.ByteWidth      = sizeof(Instance) * EffectSystem::MAX_PARTICLES;
    buffer.Usage          = D3D11_USAGE_DYNAMIC;
    buffer.BindFlags      = D3D11_BIND_VERTEX_BUFFER;
    buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if(FAILED(device->CreateBuffer(&buffer, nullptr, mInstances.ReleaseAndGetAddressOf()))) return false;

    // 不透明物の奥にある粒子は隠し、粒子自身は深度を書き込まない
    D3D11_DEPTH_STENCIL_DESC depth = {};
    depth.DepthEnable    = TRUE;
    depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    depth.DepthFunc      = D3D11_COMPARISON_LESS_EQUAL;
    if(FAILED(device->CreateDepthStencilState(&depth, mDepth.ReleaseAndGetAddressOf()))) return false;

    D3D11_BLEND_DESC blend = {};
    auto& target           = blend.RenderTarget[0];
    target.BlendEnable = TRUE;

    // 火花は明るい背景にも色を残し、アルファがゼロの光は加算する
    target.SrcBlend              = D3D11_BLEND_ONE;
    target.DestBlend             = D3D11_BLEND_INV_SRC_ALPHA;
    target.BlendOp               = target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    target.SrcBlendAlpha         = D3D11_BLEND_ZERO;
    target.DestBlendAlpha        = D3D11_BLEND_ONE;
    target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if(FAILED(device->CreateBlendState(&blend, mBlend.ReleaseAndGetAddressOf()))) return false;

    return DirectXManager::createBuffer(nullptr, sizeof(Matrices), D3D11_BIND_CONSTANT_BUFFER,
        mMatrices.ReleaseAndGetAddressOf());
}

// -------------------------------------------------------------------
// パーティクルの一括描画
// -------------------------------------------------------------------
void EffectRenderer::draw(const RenderContext& rc, const std::vector<Particle>& particles)
{
    if(particles.empty() || (!mMatrices && !setup())) return;

    auto* context                   = rc.pContext;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if(FAILED(context->Map(mInstances.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;

    auto* instance   = static_cast<Instance*>(mapped.pData);
    const UINT count = static_cast<UINT>((std::min)(particles.size(), EffectSystem::MAX_PARTICLES));

    // インスタンスデータの設定
    for(UINT i = 0; i < count; ++i)
    {
        const Particle& p = particles[i];
        float fade        = 1.0f - p.age / p.lifetime;
        instance[i].center = {p.position.x, p.position.y, p.position.z, p.size * (0.5f + fade)};
        instance[i].color  = {p.color.x, p.color.y, p.color.z, fade};
        instance[i].motion = {p.velocity.x, p.velocity.y, p.velocity.z, (std::min)(p.age, p.trailTime)};
    }

    context->Unmap(mInstances.Get(), 0);

    Matrices data;
    XMStoreFloat4x4(&data.view, XMMatrixTranspose(rc.viewMatrix));
    XMStoreFloat4x4(&data.projection, XMMatrixTranspose(rc.projectionMatrix));
    context->UpdateSubresource(mMatrices.Get(), 0, nullptr, &data, 0, 0);
    context->VSSetConstantBuffers(0, 1, mMatrices.GetAddressOf());
    context->VSSetShader(mVS.Get(), nullptr, 0);
    context->PSSetShader(mPS.Get(), nullptr, 0);
    context->IASetInputLayout(mLayout.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    const UINT stride = sizeof(Instance);
    const UINT offset = 0;
    context->IASetVertexBuffers(0, 1, mInstances.GetAddressOf(), &stride, &offset);

    // 全粒子を一括描画し、出力状態を戻す
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11DepthStencilState> depth;
    float factors[4];
    UINT mask, reference;
    context->OMGetBlendState(blend.GetAddressOf(), factors, &mask);
    context->OMGetDepthStencilState(depth.GetAddressOf(), &reference);

    context->OMSetDepthStencilState(mDepth.Get(), 0);
    context->OMSetBlendState(mBlend.Get(), nullptr, 0xffffffff);
    context->DrawInstanced(6, count, 0, 0);
    rc.triangles += 2 * count;

    // ブレンドと深度ステートの復元
    context->OMSetBlendState(blend.Get(), factors, mask);
    context->OMSetDepthStencilState(depth.Get(), reference);
}
