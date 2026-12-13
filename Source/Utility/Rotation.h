#pragma once

#include <DirectXMath.h>

namespace Ark::Utility
{
    // a と b が表すローカル軸を引数の順に指定する
    enum class AxisPair
    {
        XY, YZ, ZX, XZ, ZY, YX
    };

    // a, b は互いに直交する単位ベクトル。平行移動と拡縮を含まない逆回転を返す
    inline DirectX::XMMATRIX XM_CALLCONV inverseRotationFromAxes(
        DirectX::FXMVECTOR a, DirectX::FXMVECTOR b, AxisPair axes = AxisPair::XY) noexcept
    {
        using namespace DirectX;

        // 左手座標系で右が +X、上が +Y、前が +Z。軸は方向なので w を 0 にする
        const XMVECTOR first = XMVectorSetW(a, 0.0f);
        const XMVECTOR second = XMVectorSetW(b, 0.0f);
        const XMVECTOR cross = XMVector3Cross(first, second);

        // X×Y=Z、Y×Z=X、Z×X=Y。逆順なら外積の符号を反転して行列式を +1 に保つ
        // 行ベクトル vWorld = vLocal * R に合わせ、R の各行を X, Y, Z, 同次成分の順に並べる
        XMMATRIX rotation;
        switch(axes)
        {
        case AxisPair::XY:
            rotation = XMMATRIX(first, second, cross, g_XMIdentityR3);
            break;
        case AxisPair::YZ:
            rotation = XMMATRIX(cross, first, second, g_XMIdentityR3);
            break;
        case AxisPair::ZX:
            rotation = XMMATRIX(second, cross, first, g_XMIdentityR3);
            break;
        case AxisPair::XZ:
            rotation = XMMATRIX(first, XMVectorNegate(cross), second, g_XMIdentityR3);
            break;
        case AxisPair::ZY:
            rotation = XMMATRIX(XMVectorNegate(cross), second, first, g_XMIdentityR3);
            break;
        case AxisPair::YX:
            rotation = XMMATRIX(second, first, XMVectorNegate(cross), g_XMIdentityR3);
            break;
        default:
            return XMMatrixIdentity();
        }

        // 正規直交基底では R の逆行列は転置。各軸が列になり、vWorld * Rᵀ で各軸との内積を得る
        return XMMatrixTranspose(rotation);
    }
}
