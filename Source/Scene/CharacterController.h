#pragma once

#include "SkinnedModel.h"
#include "Camera.h"
#include <chrono>

namespace Ark::Scene
{
    // Layoutの床と立方体を使った三人称操作
    class CharacterController
    {
    public:
        bool setup();
        void update();

    private:
        SkinnedModel* mPlayer = nullptr;
        Camera* mCamera = nullptr;
        float mYaw = 0.0f;          // カメラの水平角
        float mPitch = 0.18f;       // カメラの俯角
        float mDistance = 4.4f;     // 注視点からの距離
        float mFacing = 0.0f;       // 移動方向
        float mVelocity = 0.0f;     // 鉛直速度
        float mAirTime = 0.0f;      // 離地からの経過時間
        float mLanding = 0.0f;      // 着地動作の残り時間
        std::chrono::steady_clock::time_point mLastUpdate;
    };
}
