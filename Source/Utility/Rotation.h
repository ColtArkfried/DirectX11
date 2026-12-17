#pragma once

#include "../Common.h"

namespace Ark::Utility
{
    // a と b が表すローカル軸を引数の順に指定する
    enum class AxisPair
    {
        XY, YZ, ZX, XZ, ZY, YX
    };

    // -------------------------------------------------------------------
    // 正規直交した回転部分だけを転置し、ビュー行列の平行移動は除く
    // -------------------------------------------------------------------
    inline DirectX::XMMATRIX XM_CALLCONV inverseRotation(DirectX::FXMMATRIX matrix) noexcept
    {
        using namespace DirectX;
        return XMMatrixTranspose(XMMATRIX(matrix.r[0], matrix.r[1], matrix.r[2], g_XMIdentityR3));
    }

    // -------------------------------------------------------------------
    // ほぼ正規直交した軸のうち a の向きを優先し、丸め誤差を補正する
    // -------------------------------------------------------------------
    inline DirectX::XMMATRIX XM_CALLCONV inverseRotationFromAxes(
        DirectX::FXMVECTOR a, DirectX::FXMVECTOR b, AxisPair axes = AxisPair::XY) noexcept
    {
        using namespace DirectX;

        // 左手座標系で右が +X、上が +Y、前が +Z。軸は方向なので w を 0 にする
        const XMVECTOR first  = XMVector3Normalize(XMVectorSetW(a, 0.0f));
        const XMVECTOR normal = XMVector3Cross(first, b);
        // ゼロ軸やほぼ平行な軸からは安定した回転を復元できない
        if(XMVectorGetX(XMVector3LengthSq(normal)) <= 1e-12f)
        {
            return XMMatrixIdentity();
        }
        const XMVECTOR cross  = XMVector3Normalize(normal);
        const XMVECTOR second = XMVector3Cross(cross, first);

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
        return inverseRotation(rotation);
    }
}
