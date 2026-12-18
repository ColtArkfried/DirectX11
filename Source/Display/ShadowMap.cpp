#include "../Scene.h"
#include "../Control.h"
#include "../Display.h"
#include "../Utility.h"
#include "../Device.h"
#include <cmath>

namespace
{
    constexpr UINT SIZE_PX     = 2048;
    constexpr float WIDE_WIDTH = 256.0f;
    constexpr float NEAR_WIDTH = 24.0f;

    struct SHADOW_BUFFER
    {
        XMFLOAT4X4 viewProjection;
        UINT lightNumber; // 1 始まり。未設定時は 0
        XMFLOAT3 origin;
    };
}

// -------------------------------------------------------------------
// シャドウマップの初期設定
// -------------------------------------------------------------------
bool ShadowMap::setup(ID3D11Device* device, bool flashlight)
{
    D3D11_RASTERIZER_DESC raster = {};
    raster.FillMode             = D3D11_FILL_SOLID;
    raster.CullMode             = D3D11_CULL_NONE;
    raster.DepthClipEnable      = TRUE;
    raster.DepthBias            = flashlight ? 16 : 256;
    raster.SlopeScaledDepthBias = 1.5f;
    raster.DepthBiasClamp       = 0.001f;
    if(FAILED(device->CreateRasterizerState(&raster, mRasterizer.ReleaseAndGetAddressOf()))) return false;

    return Device::DirectXManager::createBuffer(nullptr, sizeof(SHADOW_BUFFER),
        D3D11_BIND_CONSTANT_BUFFER, mBuffer.GetAddressOf());
}

// -------------------------------------------------------------------
// 平行光源のシャドウマップ描画
// -------------------------------------------------------------------
void ShadowMap::render(ID3D11DeviceContext* context, const std::vector<Model*>& models,
    const Camera& camera, const LightBuffer::ShadowLight& shadow, Range range)
{
    const Pass pass   = range == Range::Near ? Pass::Near : Pass::Wide;
    const float width = range == Range::Near ? NEAR_WIDTH : WIDE_WIDTH;
    const float texel = width / SIZE_PX;

    // 影を描かないフレームに前回の光源情報を残さない
    if(!camera.getSettings().shadows || !shadow.light)
    {
        ID3D11Buffer* disabled = nullptr;
        context->PSSetConstantBuffers(static_cast<UINT>(pass), 1, &disabled);
        return;
    }

    const auto& dir = shadow.light->getDirection();
    XMVECTOR up     = std::abs(dir.y) > 0.99f ? g_XMIdentityR2 : g_XMIdentityR1;
    XMMATRIX view   = XMMatrixLookToLH(XMVectorZero(), XMLoadFloat3(&dir), up);

    // カメラ前方を中心にし、光源空間でテクセル単位に揃えて影のちらつきを抑える
    const auto forward = camera.getForward();
    XMVECTOR center    = XMLoadFloat3(&camera.getPosition()) + XMLoadFloat3(&forward) * (width * 0.25f);
    XMVECTOR local     = XMVector3TransformCoord(center, view);
    view *= XMMatrixTranslation(
        -std::round(XMVectorGetX(local) / texel) * texel,
        -std::round(XMVectorGetY(local) / texel) * texel,
        width - XMVectorGetZ(local));

    XMMATRIX projection = XMMatrixOrthographicLH(width, width, 0.0f, width * 2.0f);

    renderLight({context, view, projection}, models, pass, shadow.index + 1, {});
}

// -------------------------------------------------------------------
// 懐中電灯のシャドウマップ描画
// -------------------------------------------------------------------
void ShadowMap::renderFlashlight(ID3D11DeviceContext* context, const std::vector<Model*>& models,
    const Camera& camera)
{
    if(!camera.getSettings().shadows || !camera.isFlashlightOn())
    {
        ID3D11Buffer* disabled = nullptr;
        context->PSSetConstantBuffers(static_cast<UINT>(Pass::Flashlight), 1, &disabled);
        return;
    }

    XMFLOAT3 origin, direction;
    XMMATRIX view;

    if(camera.getFlashlightPose(origin, direction))
    {
        view = XMMatrixLookToLH(XMLoadFloat3(&origin), XMLoadFloat3(&direction), g_XMIdentityR1);
    }
    else
    {
        // 自由視点ではカメラの右下から5単位先を照らす
        const XMMATRIX inverse  = Utility::inverseRotation(camera.getViewMatrix());
        const XMVECTOR position = XMLoadFloat3(&camera.getPosition());
        XMVECTOR eye            = position + inverse.r[0] * 0.22f - inverse.r[1] * 0.16f;
        XMVECTOR target         = position + inverse.r[2] * 5.0f;
        view = XMMatrixLookAtLH(eye, target, inverse.r[1]);
        XMStoreFloat3(&origin, eye);
    }

    float range         = camera.getSettings().flashlightRange;
    XMMATRIX projection = XMMatrixPerspectiveFovLH(XMConvertToRadians(46.0f), 1.0f,
        (std::min)(0.04f, range * 0.1f), range);
    renderLight({context, view, projection}, models, Pass::Flashlight, 1, origin);
}

// -------------------------------------------------------------------
// 光源から見た深度の描画と影用の定数設定
// -------------------------------------------------------------------
void ShadowMap::renderLight(const RenderContext& rc, const std::vector<Model*>& models,
    Pass pass, UINT number, const XMFLOAT3& origin)
{
    auto* context         = rc.pContext;
    const bool flashlight = pass == Pass::Flashlight;
    const UINT size       = flashlight ? 1024 : SIZE_PX;
    const UINT slot       = static_cast<UINT>(pass);

    // t6～t11 はカメラ深度・環境光・画面空間反射で使用する
    const UINT textureSlot = pass == Pass::Near ? 12 : slot + 1;
    if((!mBuffer && !setup(Device::DirectXManager::getDevice().Get(), flashlight)) ||
        !mMap.render(rc, models, size, size, textureSlot, mRasterizer.Get()))
    {
        ID3D11Buffer* disabled = nullptr;
        context->PSSetConstantBuffers(slot, 1, &disabled);
        return;
    }

    // シャドウマップ用の定数バッファ更新
    SHADOW_BUFFER data = {};
    XMStoreFloat4x4(&data.viewProjection, XMMatrixTranspose(rc.viewMatrix * rc.projectionMatrix));
    data.lightNumber = number;
    data.origin      = origin;
    context->UpdateSubresource(mBuffer.Get(), 0, nullptr, &data, 0, 0);
    context->PSSetConstantBuffers(slot, 1, mBuffer.GetAddressOf());
}
