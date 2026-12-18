#pragma once

#include <cstdint>

namespace Ark::Display
{
    struct RenderSettings;

    // -------------------------------------------------------------------
    // シーンの描画と描画リソースの管理
    // -------------------------------------------------------------------
    class SceneRenderer
    {
    public:
        SceneRenderer(void) = delete;

        static void drawAll(void);
        static void cleanup(void);

        static RenderSettings& getRenderSettings(void);
        static bool hasReflections(void);
        static uint64_t getTriangleCount(void);
    };
}
