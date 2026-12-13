#include "FrameOverlay.h"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")

using namespace Ark::Display;

bool FrameOverlay::setup(IDXGISwapChain* swapChain)
{
    ComPtr<IDXGISurface> surface;
    ComPtr<IDWriteFactory> factory;
    if(FAILED(swapChain->GetBuffer(0, IID_PPV_ARGS(surface.GetAddressOf()))) ||
       FAILED(D2D1CreateDeviceContext(surface.Get(), nullptr, mContext.GetAddressOf())) ||
       FAILED(mContext->CreateSolidColorBrush(D2D1::ColorF(0xffffff), mBrush.GetAddressOf())) ||
       FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
           reinterpret_cast<IUnknown**>(factory.GetAddressOf()))) ||
       FAILED(factory->CreateTextFormat(L"Consolas", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
           DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 17.0f, L"en-us", mFormat.GetAddressOf())))
    {
        return false;
    }
    mContext->SetUnitMode(D2D1_UNIT_MODE_PIXELS);
    mContext->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
    mFormat->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    return true;
}

void FrameOverlay::draw(float fps, uint64_t triangles, const XMFLOAT3& position)
{
    if(!mFormat) return;
    wchar_t rate[32] = L"--";
    if(fps > 0.0f) swprintf_s(rate, L"%.1f", fps);
    wchar_t stats[128];
    swprintf_s(stats, L"FPS  %ls    POLYGONS  %llu", rate, triangles);
    wchar_t camera[192];
    swprintf_s(camera, L"CAM  X %.2f   Y %.2f   Z %.2f", position.x, position.y, position.z);

    // 等幅フォントに合わせ、座標の桁数が増えても背景を広げる
    const float right = 40.0f + 9.5f * static_cast<float>((std::max)(wcslen(stats), wcslen(camera)));
    mContext->BeginDraw();
    mBrush->SetColor(D2D1::ColorF(0x08121e, 0.82f));
    mContext->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(14, 14, right, 78), 6, 6), mBrush.Get());
    mBrush->SetColor(D2D1::ColorF(0x81e6ff));
    mContext->DrawText(stats, static_cast<UINT32>(wcslen(stats)), mFormat.Get(),
        D2D1::RectF(27, 22, right, 46), mBrush.Get());
    mBrush->SetColor(D2D1::ColorF(0xffffff));
    mContext->DrawText(camera, static_cast<UINT32>(wcslen(camera)), mFormat.Get(),
        D2D1::RectF(27, 46, right, 74), mBrush.Get());
    if(FAILED(mContext->EndDraw()))
    {
        DUMP(L"計測値の描画に失敗しました");
        mFormat.Reset();
    }
}
