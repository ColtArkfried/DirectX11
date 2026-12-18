#include "../Common.h"
#include <algorithm>
#include "../Utility.h"
#include "../Display.h"

// -------------------------------------------------------------------
// スタティックメンバー
// -------------------------------------------------------------------
float  FrameController::mTargetFps;
double FrameController::mTargetFrameTimeMs;
float  FrameController::mSimulationDeltaTime;
float  FrameController::mDeltaTime;
float  FrameController::mCurrentFps;
Timer  FrameController::mFrameTimer;

// -------------------------------------------------------------------
// フレーム開始時のタイマー設定
// -------------------------------------------------------------------
void FrameController::beginFrame(float targetFps)
{
    if(targetFps <= 0.0f)
    {
        targetFps = MINIMUM_FPS;
    }

    // 処理落ちで機体や弾が一度に進みすぎないようにする
    using Clock = std::chrono::steady_clock;
    const auto now       = Clock::now();
    static auto previous = now;
    const float elapsed  = std::chrono::duration<float>(now - previous).count();

    mSimulationDeltaTime = (std::min)(elapsed, 0.05f);
    previous             = now;

    mTargetFps         = targetFps;
    mTargetFrameTimeMs = 1000.0 / static_cast<double>(mTargetFps);
    mFrameTimer.start(mTargetFrameTimeMs);
}

// -------------------------------------------------------------------
// フレームの待機処理とFPSの計算
// -------------------------------------------------------------------
void FrameController::endFrame()
{
    // Timerで指定時間（16.66msなど）が経過するまで待機
    while(!mFrameTimer.isTimeUp())
    {
        // CPUを占有しないようにスリープ
        std::this_thread::yield();
    }

    // デルタタイム（秒）の計算（目標時間を秒に換算）
    mDeltaTime = static_cast<float>(mTargetFrameTimeMs / 1000.0);

    // 平均FPSの計算(0.5秒間隔)
    using Clock = std::chrono::steady_clock;
    const auto now         = Clock::now();
    static auto start      = now;
    static unsigned frames = 0;
    const float elapsed    = std::chrono::duration<float>(now - start).count();

    if(elapsed >= 0.5f)
    {
        mCurrentFps = frames / elapsed;
        frames      = 0;
        start       = now;
    }

    ++frames;
}
