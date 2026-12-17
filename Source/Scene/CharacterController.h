#pragma once

#include "Character.h"
#include "Camera.h"
#include "StreetCollision.h"
#include <chrono>

namespace Ark::Scene
{
    struct CameraAvoidanceSettings
    {
        float coverageThreshold  = 0.7f;
        float blockedDuration    = 0.15f;
        float directionHold      = 0.4f;
        float ignoredObjectWidth = 0.8f;
        float playerHalfWidth    = 0.36f;
        float cameraRadius       = 0.14f;
        float retractRate        = 14.0f;
        float extendRate         = 2.5f;
        float turnRate           = XMConvertToRadians(120.0f);
        float minimumDistance    = 0.2f;
    };

    // プリミティブと街路に対応した三人称操作
    class CharacterController
    {
    public:
        bool setup(bool city, const WString& shaderPath = {}, bool useFallback = true);
        const Character* player() const;
        bool isActive() const { return mPlayer != nullptr; }
        bool submit(const WString& id, const CharacterCommand& command);
        void update(bool firing = false);

    private:
        CharacterCommand readInput(float dt);
        CharacterCommand readFlightInput(float dt);
        CharacterCommand steerEnemy(Character& pilot, float dt, bool& firing) const;
        void updateLasers(Character& pilot, float dt, bool firing);
        void updateCamera(float dt, const Character& player);

        Model* mPlayer  = nullptr; // ユーザー入力とカメラ追従の対象
        Camera* mCamera = nullptr;

        StreetCollision mStreets;
        bool mCity = false;

        XMFLOAT4 mFlightOrientation = {0, 0, 0, 1}; // 旋回時の傾きを加える前の飛行姿勢
        float mThrottle             = 0.0f;         // 現在の推力
        float mTurnRate             = 0.0f;         // 水平旋回の角速度
        float mPitchRate            = 0.0f;         // 機首の上下の角速度

        float mYaw      = 0.0f;  // カメラの水平角
        float mPitch    = 0.18f; // カメラの俯角
        float mDistance = 3.3f;  // 注視点からの距離

        float mMoveYaw = 0.0f; // 移動入力を開始したときの水平角
        int mInputX    = 0;    // 前回の左右入力
        int mInputZ    = 0;    // 前回の前後入力

        float mFocusY     = 0.0f; // 段差を平滑化した注視点の高さ
        float mFocusSpeed = 0.0f; // 注視点の上下速度

        float mExtendDelay   = 0.0f;  // 障害物を抜けてから距離を戻すまでの時間
        float mEyeDistance   = 0.0f;  // 回避中の実際のカメラ距離
        bool mEyePlaced      = false; // 追従開始時の配置が済んだか
        bool mRecoveringView = false; // 遮蔽物の縁を回り込んでいる間は経路を再判定する
        float mBlockedTime   = 0.0f;  // 遮蔽や過度な接近が続いた時間

        float mRearTurnTime  = 0.0f; // 背後への旋回開始からの時間
        float mRearTurnStart = 0.0f; // 旋回開始時の水平角
        float mRearTurnArc   = 0.0f; // 背面までの最短回転角
        float mTurnHold      = 0.0f; // 選択した回転方向を維持する時間
        int mTurnSign        = 0;    // 維持中の回転方向

        bool mReturningEye  = false; // 行き止まりから安全な視点へ復帰中
        float mEyeStuckTime = 0.0f;  // 接触で視点の追従が止まった時間

        std::chrono::steady_clock::time_point mLastUpdate;
    };
}
