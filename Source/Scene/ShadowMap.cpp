#include "ShadowMap.h"
#include "Camera.h"
#include "Model.h"
#include "../Device/DirectXManager.h"
#include <cmath>

using namespace Ark::Scene;

namespace
{
    constexpr UINT SIZE_PX = 2048;
    constexpr float WIDTH = 256.0f;
    constexpr float TEXEL = WIDTH / SIZE_PX;

    struct SHADOW_BUFFER
    {
        XMFLOAT4X4 viewProjection;
        UINT lightNumber; // 1 始まり。未設定時は 0
        XMFLOAT3 origin;
    };
}

bool ShadowMap::setup(ID3D11Device* device, bool flashlight)
{
    D3D11_SAMPLER_DESC sampler = {};
    sampler.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
    sampler.BorderColor[0] = 1.0f;
    sampler.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    sampler.MaxAnisotropy = 1;
    if(FAILED(device->CreateSamplerState(&sampler, mSampler.ReleaseAndGetAddressOf()))) return false;

    D3D11_RASTERIZER_DESC raster = {};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    raster.DepthClipEnable = TRUE;
    raster.DepthBias = flashlight ? 16 : 256;
    raster.SlopeScaledDepthBias = 1.5f;
    raster.DepthBiasClamp = 0.001f;
    if(FAILED(device->CreateRasterizerState(&raster, mRasterizer.ReleaseAndGetAddressOf()))) return false;

    return Device::DirectXManager::createBuffer(nullptr, sizeof(SHADOW_BUFFER),
        D3D11_BIND_CONSTANT_BUFFER, mBuffer.GetAddressOf());
}

void ShadowMap::render(ID3D11DeviceContext* context, const std::vector<Model*>& models,
    const Camera& camera, const LightBuffer::ShadowLight& shadow)
{
    if(!shadow.light)
    {
        ID3D11Buffer* disabled = nullptr;
        context->PSSetConstantBuffers(3, 1, &disabled);
        return;
    }

    const auto& dir = shadow.light->getDirection();
    XMVECTOR up = std::abs(dir.y) > 0.99f ? g_XMIdentityR2 : g_XMIdentityR1;
    XMMATRIX view = XMMatrixLookToLH(XMVectorZero(), XMLoadFloat3(&dir), up);

    // カメラ前方を中心にし、光源空間でテクセル単位に揃えて影のちらつきを抑える
    const auto forward = camera.getForward();
    XMVECTOR center = XMLoadFloat3(&camera.getPosition()) + XMLoadFloat3(&forward) * (WIDTH * 0.25f);
    XMVECTOR local = XMVector3TransformCoord(center, view);
    view *= XMMatrixTranslation(
        -std::round(XMVectorGetX(local) / TEXEL) * TEXEL,
        -std::round(XMVectorGetY(local) / TEXEL) * TEXEL,
        WIDTH - XMVectorGetZ(local));
    XMMATRIX projection = XMMatrixOrthographicLH(WIDTH, WIDTH, 0.0f, WIDTH * 2.0f);

    renderLight({context, view, projection}, models, false, shadow.index + 1, {});
}

void ShadowMap::renderFlashlight(ID3D11DeviceContext* context, const std::vector<Model*>& models,
    const Camera& camera)
{
    if(!camera.isFlashlightOn()) return;

    // 視点の右下に光源を置き、前方の注視点に向ける
    // ビュー行列の回転部を転置し、逆変換の平行移動にはカメラ座標を使う
    XMMATRIX basis = camera.getViewMatrix();
    basis.r[3] = g_XMIdentityR3;
    XMMATRIX inverse = XMMatrixTranspose(basis);
    inverse.r[3] = XMVectorSetW(XMLoadFloat3(&camera.getPosition()), 1.0f);
    XMVECTOR eye = inverse.r[3] + inverse.r[0] * 0.22f - inverse.r[1] * 0.16f;
    XMVECTOR target = inverse.r[3] + inverse.r[2] * 5.0f;
    XMMATRIX view = XMMatrixLookAtLH(eye, target, inverse.r[1]);
    float range = camera.getSettings().flashlightRange;
    XMMATRIX projection = XMMatrixPerspectiveFovLH(XMConvertToRadians(46.0f), 1.0f,
        (std::min)(0.04f, range * 0.1f), range);
    XMFLOAT3 origin;
    XMStoreFloat3(&origin, eye);
    renderLight({context, view, projection}, models, true, 1, origin);
}

void ShadowMap::renderLight(const RenderContext& rc, const std::vector<Model*>& models,
    bool flashlight, UINT number, const XMFLOAT3& origin)
{
    auto* context = rc.pContext;
    const UINT size = flashlight ? 1024 : SIZE_PX;
    const UINT slot = flashlight ? 4 : 3;
    if((!mBuffer && !setup(Device::DirectXManager::getDevice().Get(), flashlight)) ||
        !mMap.render(rc, models, size, size, slot + 1, mRasterizer.Get()))
    {
        ID3D11Buffer* disabled = nullptr;
        context->PSSetConstantBuffers(slot, 1, &disabled);
        return;
    }

    SHADOW_BUFFER data = {};
    XMStoreFloat4x4(&data.viewProjection, XMMatrixTranspose(rc.viewMatrix * rc.projectionMatrix));
    data.lightNumber = number;
    data.origin = origin;
    context->UpdateSubresource(mBuffer.Get(), 0, nullptr, &data, 0, 0);
    context->PSSetConstantBuffers(slot, 1, mBuffer.GetAddressOf());
    context->PSSetSamplers(1, 1, mSampler.GetAddressOf());
}
