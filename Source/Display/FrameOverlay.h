#pragma once

#include "../Common.h"
#include <d2d1_1.h>
#include <dwrite.h>

namespace Ark::Display
{
    // シーン描画後のバックバッファに計測値を重ねる
    class FrameOverlay
    {
    public:
        bool setup(IDXGISwapChain* swapChain);
        void draw(float fps, uint64_t triangles, const XMFLOAT3& position);

    private:
        ComPtr<ID2D1DeviceContext> mContext;
        ComPtr<ID2D1SolidColorBrush> mBrush;
        ComPtr<IDWriteTextFormat> mFormat;
    };
}
