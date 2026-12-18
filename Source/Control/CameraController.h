#pragma once

#include "../Scene/Character.h"
#include "../Scene/Camera.h"

namespace Ark::Control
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

    // 操作中のキャラクターを追従するカメラ
    class CameraController
    {
    public:
        CameraController(void) = delete;

        static void setup(const Scene::Character& player, bool city);
        static void update(float dt, const Scene::Character& player, bool manualCamera);
        static float rotate(float x, float y);
        static void zoom(float wheel);
        static float yaw(void) { return mView.yaw; }

    private:
        struct View
        {
            float shakePhase = 0.0f; // ブースト時の振動の位相

            float yaw      = 0.0f;  // カメラの水平角
            float pitch    = 0.18f; // カメラの俯角
            float distance = 3.3f;  // 注視点からの距離

            float focusY     = 0.0f; // 段差を平滑化した注視点の高さ
            float focusSpeed = 0.0f; // 注視点の上下速度

            float extendDelay   = 0.0f;  // 障害物を抜けてから距離を戻すまでの時間
            float eyeDistance   = 0.0f;  // 回避中の実際のカメラ距離
            bool eyePlaced      = false; // 追従開始時の配置が済んだか
            bool recoveringView = false; // 遮蔽物の縁を回り込んでいる間は経路を再判定する
            float blockedTime   = 0.0f;  // 遮蔽や過度な接近が続いた時間

            float rearTurnTime  = 0.0f; // 背後への旋回開始からの時間
            float rearTurnStart = 0.0f; // 旋回開始時の水平角
            float rearTurnArc   = 0.0f; // 背面までの最短回転角
            float turnHold      = 0.0f; // 選択した回転方向を維持する時間
            int turnSign        = 0;    // 維持中の回転方向

            bool returningEye  = false; // 行き止まりから安全な視点へ復帰中
            float eyeStuckTime = 0.0f;  // 接触で視点の追従が止まった時間
        };

        static View mView; // 追従位置と遮蔽物の回避状態
        inline static bool mCity = false; // 街路でのライト制御
    };
}
