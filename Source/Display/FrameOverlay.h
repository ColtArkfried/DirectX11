#pragma once

#include "../Common.h"
#include <d2d1_1.h>
#include <dwrite.h>

namespace Ark::Scene
{
    class Camera;
}

namespace Ark::Display
{
    struct RenderSettings
    {
        bool bloom = false;
        bool culling = true;
        bool ssr = false;
    };

    class FrameOverlay
    {
    public:
        bool setup(IDXGISwapChain* swapChain);
        bool update(RenderSettings& settings, Scene::Camera* camera, bool bloomReady, bool ssrReady);
        void draw(float fps, uint64_t triangles, const XMFLOAT3& position, const RenderSettings& settings);

    private:
        void drawPanel(const RenderSettings& settings);
        bool mOpen = true;
        bool mAvailable[3] = {};
        int mDrag = -1;
        float mValues[7] = {};
        ComPtr<ID2D1DeviceContext> mContext;
        ComPtr<ID2D1SolidColorBrush> mBrush;
        ComPtr<IDWriteTextFormat> mFormat;
    };
}
