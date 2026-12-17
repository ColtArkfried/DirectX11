#include "../Scene.h"

#include <cmath>

// -------------------------------------------------------------------
// コンストラクタ
// -------------------------------------------------------------------
Light::Light(LightType type) : mLightType(type)
{
    setType(ObjectType::eLight);
    setDirection({-0.5f, -1.0f, 0.5f});
}

// -------------------------------------------------------------------
// 光の向きの設定
// -------------------------------------------------------------------
bool Light::setDirection(const XMFLOAT3& direction)
{
    const XMVECTOR v     = XMLoadFloat3(&direction);
    const float lengthSq = XMVectorGetX(XMVector3LengthSq(v));
    if(!std::isfinite(lengthSq) || lengthSq <= 0.0f) return false;

    XMStoreFloat3(&mDirection, XMVector3Normalize(v));
    return true;
}

// -------------------------------------------------------------------
// 光源色の設定
// -------------------------------------------------------------------
bool Light::setColor(const XMFLOAT3& color)
{
    if(!std::isfinite(color.x) || !std::isfinite(color.y) || !std::isfinite(color.z) ||
       color.x < 0.0f || color.y < 0.0f || color.z < 0.0f) return false;

    mColor = color;
    return true;
}

// -------------------------------------------------------------------
// 光の強さの設定
// -------------------------------------------------------------------
bool Light::setIntensity(float intensity)
{
    if(!std::isfinite(intensity) || intensity < 0.0f) return false;

    mIntensity = intensity;
    return true;
}

// -------------------------------------------------------------------
// 光の届く範囲の設定
// -------------------------------------------------------------------
bool Light::setRange(float range)
{
    if(!std::isfinite(range) || range <= 0.0f) return false;

    mRange = range;
    return true;
}
