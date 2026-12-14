#include "FrameOverlay.h"
#include "../Device.h"
#include "../Scene/Camera.h"
#include <algorithm>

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

namespace
{
    constexpr UINT TEXT_COLOR = 0xff9933;
    constexpr float LEFT = 14, RIGHT = 370, TOP = 88, HEADER = 38, ROW = 36;
    constexpr float TRACK = LEFT + 125, WIDTH = 140;
    struct Slider
    {
        const wchar_t* label;
        float low;
        float high;
        int decimals;
    };
    constexpr Slider SLIDERS[] =
    {
        {L"Sky red", 0, 1, 2},
        {L"Sky green", 0, 1, 2},
        {L"Sky blue", 0, 1, 2},
        {L"Brightness", 0, 4, 2},
        {L"Fog density", 0, 0.2f, 4},
        {L"Fog start", 0, 50.0f, 1},
        {L"Far clip", 5, 1000, 1}
    };
    constexpr float BOTTOM = TOP + HEADER + ROW * (3 + std::size(SLIDERS));
}

bool FrameOverlay::update(RenderSettings& settings, Scene::Camera* camera, bool bloomReady, bool ssrReady)
{
    if(!mFormat || !camera) return false;
    if(Input::isKeyTrigger(VK_F1)) mOpen = !mOpen;
    const bool click = Input::isMouseTrigger(MouseButton::eLeft);
    const auto mouse = click ? Input::getLeftClickPosition() : Input::getMousePosition();
    const bool inside = mouse.x >= LEFT && mouse.x < RIGHT && mouse.y >= TOP &&
        mouse.y < (mOpen ? BOTTOM : TOP + HEADER);
    if(click || !Input::isMouseDown(MouseButton::eLeft) || !mOpen) mDrag = -1;
    if(click && inside && mouse.y < TOP + HEADER)
    {
        mOpen = !mOpen;
        mDrag = -1;
    }
    if(!mOpen) return inside;

    mAvailable[0] = bloomReady;
    mAvailable[1] = true;
    mAvailable[2] = ssrReady;
    if(click && inside && mouse.y >= TOP + HEADER)
    {
        int row = static_cast<int>((mouse.y - TOP - HEADER) / ROW);
        bool* switches[] = {&settings.bloom, &settings.culling, &settings.ssr};
        if(row < 3)
        {
            if(mAvailable[row]) *switches[row] = !*switches[row];
        }
        else if(mouse.x >= TRACK - 6 && mouse.x <= TRACK + WIDTH + 6)
        {
            mDrag = row - 3;
        }
    }

    auto view = camera->getSettings();
    float farZ = camera->getFarZ();
    float* values[] = {&view.skyTint.x, &view.skyTint.y, &view.skyTint.z, &view.skyBrightness,
        &view.fogDensity, &view.fogStart, &farZ};
    static_assert(std::size(values) == std::size(SLIDERS));
    if(mDrag >= 0)
    {
        const Slider& slider = SLIDERS[mDrag];
        const float t = std::clamp((mouse.x - TRACK) / WIDTH, 0.0f, 1.0f);
        *values[mDrag] = slider.low + (slider.high - slider.low) * t;
        camera->setSettings(view);
        camera->setFarZ(farZ);
    }
    for(size_t i = 0; i < std::size(values); ++i) mValues[i] = *values[i];
    return inside;
}

void FrameOverlay::drawPanel(const RenderSettings& settings)
{
    auto fill = [&](float x, float y, float w, float h, UINT color, float radius)
    {
        mBrush->SetColor(D2D1::ColorF(color, 0.95f));
        mContext->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + w, y + h), radius, radius), mBrush.Get());
    };
    auto label = [&](float x, float y, const wchar_t* text)
    {
        mBrush->SetColor(D2D1::ColorF(TEXT_COLOR));
        mContext->DrawText(text, static_cast<UINT32>(wcslen(text)), mFormat.Get(),
            D2D1::RectF(x, y - 11, RIGHT, y + 14), mBrush.Get());
    };
    constexpr UINT accent = 0x81e6ff;
    fill(LEFT, TOP, RIGHT - LEFT, mOpen ? BOTTOM - TOP : HEADER, 0x08121e, 7);
    label(27, TOP + HEADER / 2, L"RENDER SETTINGS");
    label(270, TOP + HEADER / 2, mOpen ? L"F1  [-]" : L"F1  [+]");
    if(!mOpen) return;

    const wchar_t* names[] = {L"F2   Bloom", L"F3   Culling", L"F4   SSR"};
    const bool enabled[] = {settings.bloom, settings.culling, settings.ssr};
    float y = TOP + HEADER + ROW / 2;
    for(int i = 0; i < 3; ++i, y += ROW)
    {
        label(27, y, names[i]);
        label(267, y, !mAvailable[i] ? L"N/A" : enabled[i] ? L"ON" : L"OFF");
        fill(308, y - 9, 40, 18, enabled[i] ? accent : 0x425469, 9);
        fill(enabled[i] ? 332.0f : 311.0f, y - 6, 12, 12, 0x08121e, 6);
    }
    fill(27, y - ROW / 2, 321, 1, 0x304357, 0);
    for(int i = 0; i < std::size(SLIDERS); ++i, y += ROW)
    {
        const auto& slider = SLIDERS[i];
        const float t = std::clamp((mValues[i] - slider.low) / (slider.high - slider.low), 0.0f, 1.0f);
        label(27, y, slider.label);
        fill(TRACK, y - 2, WIDTH, 4, 0x425469, 2);
        fill(TRACK, y - 2, WIDTH * t, 4, accent, 2);
        fill(TRACK + WIDTH * t - 6, y - 6, 12, 12, i == mDrag ? 0xffffff : accent, 6);
        wchar_t value[32];
        swprintf_s(value, L"%6.*f", slider.decimals, mValues[i]);
        label(292, y, value);
    }
}

void FrameOverlay::draw(float fps, uint64_t triangles, const XMFLOAT3& position, const RenderSettings& settings)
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
    mBrush->SetColor(D2D1::ColorF(TEXT_COLOR));
    mContext->DrawText(stats, static_cast<UINT32>(wcslen(stats)), mFormat.Get(),
        D2D1::RectF(27, 22, right, 46), mBrush.Get());
    mContext->DrawText(camera, static_cast<UINT32>(wcslen(camera)), mFormat.Get(),
        D2D1::RectF(27, 46, right, 74), mBrush.Get());
    drawPanel(settings);
    if(FAILED(mContext->EndDraw()))
    {
        DUMP(L"計測値の描画に失敗しました");
        mFormat.Reset();
    }
}
