#pragma once

#include "BaseObject.h"

namespace Ark
{
    namespace Scene
    {
        enum class LightType
        {
            eDirectional,
            ePoint
        };

        // ワールド空間の光源。点光源の位置には BaseObject の座標を使う
        class Light : public BaseObject
        {
        public:

            explicit Light(LightType type = LightType::eDirectional);

            void setup(void) override {}
            void update(void) override {}
            void cleanup(void) override {}

            LightType getLightType(void) const { return mLightType; }
            const XMFLOAT3& getDirection(void) const { return mDirection; }
            const XMFLOAT3& getColor(void) const { return mColor; }
            float getIntensity(void) const { return mIntensity; }
            bool isDiffuseOnly() const { return mDiffuseOnly; }
            void setDiffuseOnly(bool enabled) { mDiffuseOnly = enabled; }
            float getRange(void) const { return mRange; }

            // 不正な値の場合は元の設定を保つ
            bool setDirection(const XMFLOAT3& direction);
            bool setColor(const XMFLOAT3& color);
            bool setIntensity(float intensity);
            bool setRange(float range);

        private:

            LightType mLightType;
            XMFLOAT3 mDirection; // 光が進む方向(正規化済み)

            XMFLOAT3 mColor   = {1.0f, 1.0f, 1.0f};
            float mIntensity  = 1.0f;
            bool mDiffuseOnly = false; // 補助光の鏡面反射を抑える
            float mRange      = 10.0f; // 点光源の光が届く距離
        };
    }
}
