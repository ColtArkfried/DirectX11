#pragma once

#include "../Common.h"
#include <d2d1_1.h>
#include <dwrite.h>

namespace Ark::Scene
{
    class Camera;
    class Character;
}

namespace Ark::Display
{
    struct RenderSettings
    {
        bool bloom   = false;
        bool culling = true;
        bool ssr     = false;
    };

    class FrameOverlay
    {
    public:
        bool setup(IDXGISwapChain* swapChain);
        bool update(RenderSettings& settings, Scene::Camera* camera, bool bloomReady, bool ssrReady);
        void draw(const Scene::Camera& camera, const RenderSettings& settings, const Scene::Character* player = nullptr);

    private:
        void drawFlightHud(const Scene::Character& player, const Scene::Camera& camera);
        void drawTargets(const Scene::Character& player, const Scene::Camera& camera, D2D1_POINT_2F center, float radius);
        void drawPanel(const RenderSettings& settings);

        bool mOpen         = true;
        bool mFlightDebug  = false;
        bool mAvailable[3] = {};

        int mDrag        = -1;
        float mValues[7] = {};

        ComPtr<ID2D1DeviceContext> mContext;
        ComPtr<ID2D1SolidColorBrush> mBrush;
        ComPtr<IDWriteTextFormat> mFormat;
    };
}
