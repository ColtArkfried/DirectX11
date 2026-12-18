#pragma once

#include "../Utility.h"
#include <chrono>
#include <thread>

// -------------------------------------------------------------------
// namespace Ark::Display;
// -------------------------------------------------------------------
namespace Ark
{
    namespace Display
    {
        // 定数
        constexpr float MINIMUM_FPS = 30.0f;

        // -------------------------------------------------------------------
        // フレーム制御
        // -------------------------------------------------------------------
        class FrameController
        {
        public:

            // フレームの開始時に呼ぶ
            static void beginFrame(float targetFps);

            // フレームの終了時に呼び出し 指定時間を超えるまで待機する
            static void endFrame(void);

            // 機体と弾の移動に使う実測時間（秒）
            static float getSimulationDeltaTime(void) { return mSimulationDeltaTime; }

            // 目標FPSに対応する固定時間（秒）
            static const float getDeltaTime(void) { return mDeltaTime; }

            // 現在の計測FPSを取得
            static const  float getCurrentFps(void) { return mCurrentFps; }

        private:

            // クラスをインスタンス化せず関数を呼び出す設計のため削除
            FrameController(void) = delete;
            FrameController(const FrameController&) = delete;
            ~FrameController(void) = delete;
            FrameController& operator=(const FrameController&) = delete;

            static float mTargetFps;
            static double mTargetFrameTimeMs;

            static float mSimulationDeltaTime; // 実測時間（最大0.05秒）
            static float mDeltaTime;
            static float mCurrentFps;

            static Timer mFrameTimer;
        };
    }
}
