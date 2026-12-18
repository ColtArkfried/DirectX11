#include "../Common.h"
#include "../Device.h"
#include "../Scene.h"
#include "../Control.h"

#include "../Display.h"

// -------------------------------------------------------------------
// 画面表示用のブラシとフォントの作成
// -------------------------------------------------------------------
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
    constexpr float LEFT      = 14, RIGHT = 370, TOP = 88, HEADER = 38, ROW = 36;
    constexpr float TRACK     = LEFT + 125, WIDTH = 140;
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
        {L"Far clip", 5, 3500, 1}
    };
    constexpr float BOTTOM = TOP + HEADER + ROW * (3 + std::size(SLIDERS));
}

// -------------------------------------------------------------------
// 設定パネルの入力処理
// -------------------------------------------------------------------
bool FrameOverlay::update(RenderSettings& settings, Scene::Camera* camera, bool bloomReady, bool ssrReady)
{
    if(!mFormat || !camera) return false;

    // F1でパネルと飛行時のデバッグ表示を切り替える
    const bool locked = Input::isFlightMouseLocked();
    if(Input::isKeyTrigger(VK_F1))
    {
        if(locked) mFlightDebug = !mFlightDebug;
        else mOpen = !mOpen;
    }

    // クリック位置の取得
    const bool click  = !locked && Input::isMouseTrigger(MouseButton::eLeft);
    const auto mouse  = click ? Input::getLeftClickPosition() : Input::getMousePosition();
    const bool inside = !locked && mouse.x >= LEFT && mouse.x < RIGHT && mouse.y >= TOP &&
        mouse.y < (mOpen ? BOTTOM : TOP + HEADER);

    if(locked || click || !Input::isMouseDown(MouseButton::eLeft) || !mOpen) mDrag = -1;
    if(click && inside && mouse.y < TOP + HEADER)
    {
        mOpen = !mOpen;
        mDrag = -1;
    }

    if(!mOpen) return inside;

    mAvailable[0] = bloomReady;
    mAvailable[1] = true;
    mAvailable[2] = ssrReady;

    // 上3行はON/OFF、4行目以降はスライダー
    if(click && inside && mouse.y >= TOP + HEADER)
    {
        int row          = static_cast<int>((mouse.y - TOP - HEADER) / ROW);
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

    // スライダーと設定値の対応
    Scene::CameraSettings view = camera->getSettings();
    float farZ                 = camera->getFarZ();
    float* values[]            = {&view.skyTint.x, &view.skyTint.y, &view.skyTint.z, &view.skyBrightness,
        &view.fogDensity, &view.fogStart, &farZ};
    static_assert(std::size(values) == std::size(SLIDERS));

    // ドラッグ位置から設定値を計算
    if(mDrag >= 0)
    {
        const Slider& slider = SLIDERS[mDrag];
        const float t        = std::clamp((mouse.x - TRACK) / WIDTH, 0.0f, 1.0f);
        *values[mDrag] = slider.low + (slider.high - slider.low) * t;
        camera->setSettings(view);
        camera->setFarZ(farZ);
    }

    for(size_t i = 0; i < std::size(values); ++i) mValues[i] = *values[i];
    return inside;
}

// -------------------------------------------------------------------
// 設定パネルの描画
// -------------------------------------------------------------------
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
    const bool enabled[]   = {settings.bloom, settings.culling, settings.ssr};
    float y                = TOP + HEADER + ROW / 2;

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
        const float t      = std::clamp((mValues[i] - slider.low) / (slider.high - slider.low), 0.0f, 1.0f);
        label(27, y, slider.label);
        fill(TRACK, y - 2, WIDTH, 4, 0x425469, 2);
        fill(TRACK, y - 2, WIDTH * t, 4, accent, 2);
        fill(TRACK + WIDTH * t - 6, y - 6, 12, 12, i == mDrag ? 0xffffff : accent, 6);
        wchar_t value[32];
        swprintf_s(value, L"%6.*f", slider.decimals, mValues[i]);
        label(292, y, value);
    }
}

// -------------------------------------------------------------------
// 敵機の位置と距離の表示
// -------------------------------------------------------------------
void FrameOverlay::drawTargets(const Scene::Character& player, const Scene::Camera& camera, D2D1_POINT_2F center, float radius)
{
    const auto projection     = camera.getProjectionMatrix();
    const auto viewProjection = camera.getViewMatrix() * projection;

    for(const auto* enemy : Control::ObjectManager::getCharacters())
    {
        if(!enemy->isEnemy() || !enemy->isActive()) continue;

        const bool selected = player.targetId() == enemy->id() && (player.isTracking() || player.hasLock());
        const UINT color    = player.hasLock() ? 0x62ffc2 : 0x76eaff;

        // 背面でも左右が反転しないよう、透視除算前の座標から方向を求める
        const auto world = enemy->flightCenter();
        XMFLOAT4 clip;
        XMStoreFloat4(&clip, XMVector3Transform(world, viewProjection));
        const float sx     = center.x * clip.x;
        const float sy     = -center.y * clip.y;
        const float length = std::hypot(sx, sy);

        if(camera.screenDistance(clip) > Scene::Character::TARGET_RADIUS)
        {
            // 捕捉円の外は方向のみを表示し、カメラ背後の敵は二重矢印で区別する
            const float ux  = length > 0.001f ? sx / length : 0.0f;
            const float uy  = length > 0.001f ? sy / length : 1.0f;
            const int count = clip.w <= 0 ? 2 : 1;

            for(int i = 0; i < count; ++i)
            {
                const float r           = radius + 26.0f + i * 9.0f;
                const D2D1_POINT_2F tip = {center.x + ux * r, center.y + uy * r};

                for(int pass = 0; pass < 2; ++pass)
                {
                    mBrush->SetColor(pass ? D2D1::ColorF(selected ? color : 0xffcb50) : D2D1::ColorF(0x130b02, 0.9f));
                    for(float side : {-1.0f, 1.0f})
                    {
                        const D2D1_POINT_2F end = {tip.x - 9 * ux - side * 8 * uy, tip.y - 9 * uy + side * 8 * ux};
                        mContext->DrawLine(tip, end, mBrush.Get(), pass ? 3.0f : 5.0f);
                    }
                }
            }
            continue;
        }

        // 画面座標への変換
        const float dx = sx / clip.w;
        const float dy = sy / clip.w;

        const float x      = center.x + dx;
        const float y      = center.y + dy;
        const float half   = std::clamp(center.y * XMVectorGetY(projection.r[1]) / clip.w, 25.0f, 90.0f);
        const float height = half * 0.48f;

        for(int pass = 0; pass < 2; ++pass)
        {
            mBrush->SetColor(pass ? D2D1::ColorF(selected ? color : 0xff373d) : D2D1::ColorF(0x200007, 0.9f));
            const float weight = pass ? 2.5f : 5.0f;

            for(float side : {-1.0f, 1.0f})
            {
                const float edge = x + half * side;
                mContext->DrawLine({edge, y - height}, {edge, y + height}, mBrush.Get(), weight);

                for(float end : {y - height, y + height})
                {
                    mContext->DrawLine({edge, end}, {edge - side * 10, end}, mBrush.Get(), weight);
                }
            }
        }

        // 目標までの距離表示
        wchar_t range[32];
        const float distance = XMVectorGetX(XMVector3Length(world - XMLoadFloat3(&camera.getPosition())));
        swprintf_s(range, L"%.1f", distance);
        const float labelY = dy >= 0 ? y + height + 5 : y - height - 26;
        const float labelX = x - 4.7f * wcslen(range);

        mBrush->SetColor(D2D1::ColorF(0x210609, 0.84f));
        mContext->FillRectangle({labelX - 6, labelY, x + (x - labelX) + 6, labelY + 21}, mBrush.Get());
        mBrush->SetColor(D2D1::ColorF(0xff7373));
        mContext->DrawText(range, static_cast<UINT32>(wcslen(range)), mFormat.Get(),
            D2D1::RectF(labelX, labelY, x + 60, labelY + 24), mBrush.Get());
    }
}

// -------------------------------------------------------------------
// 飛行時の計器表示
// -------------------------------------------------------------------
void FrameOverlay::drawFlightHud(const Scene::Character& player, const Scene::Camera& camera)
{
    const auto size   = mContext->GetSize();
    const auto center = D2D1::Point2F(size.width * 0.5f, size.height * 0.5f);

    // 飛行速度とマップ端の警告(1単位は10m)
    const auto& flight = Control::SceneBuilder::getFlightSettings();
    if(flight.enabled)
    {
        wchar_t speed[32];
        swprintf_s(speed, L"%4.0f km/h", player.flightSpeed() * 36.0f);
        const float y = size.height - 62.0f;
        mBrush->SetColor(D2D1::ColorF(0x07111c, 0.8f));
        mContext->FillRectangle({center.x - 62, y - 5, center.x + 62, y + 26}, mBrush.Get());
        mBrush->SetColor(D2D1::ColorF(0xbceffd));
        mContext->DrawText(speed, static_cast<UINT32>(wcslen(speed)), mFormat.Get(),
            D2D1::RectF(center.x - 49, y, center.x + 62, y + 24), mBrush.Get());

        if(flight.mapHalfExtents)
        {
            const auto& limit = *flight.mapHalfExtents;
            const auto pos    = player.feet();
            const float edge  = (std::min)({limit.x - std::abs(pos.x), limit.y - std::abs(pos.y), limit.z - std::abs(pos.z)});
            if(edge < flight.boostSpeed)
            {
                mBrush->SetColor(D2D1::ColorF(0xffb450));
                mContext->DrawText(L"AREA LIMIT", 10, mFormat.Get(),
                    D2D1::RectF(center.x - 50, 68, center.x + 78, 94), mBrush.Get());
            }
        }
    }

    // 中央の捕捉範囲を細い目盛りと四方の基準線で示す
    const float radius = (std::min)(size.width, size.height) * Scene::Character::TARGET_RADIUS;
    mBrush->SetColor(D2D1::ColorF(0xd6f5ff, 0.32f));
    mContext->DrawEllipse(D2D1::Ellipse(center, radius, radius), mBrush.Get(), 1.0f);

    for(int i = 0; i < 72; ++i)
    {
        const float angle = XM_2PI * i / 72;
        const float x     = std::cos(angle), y = std::sin(angle);
        const bool major  = i % 18 == 0;
        const float inner = radius - (major ? 13 : i % 3 == 0 ? 7 : 3);
        const float outer = radius + (major ? 9 : 0);
        mBrush->SetColor(D2D1::ColorF(0xe3fbff, major ? 1.0f : 0.65f));
        mContext->DrawLine({center.x + x * inner, center.y + y * inner},
            {center.x + x * outer, center.y + y * outer}, mBrush.Get(), major ? 2.0f : 1.0f);
    }

    // 明るい背景や着弾の閃光に重なっても照準が見えるように縁取る
    const auto ring = D2D1::Ellipse(center, 17.0f, 17.0f);
    mBrush->SetColor(D2D1::ColorF(0x020914, 0.75f));
    mContext->DrawEllipse(ring, mBrush.Get(), 4.0f);
    mContext->FillEllipse(D2D1::Ellipse(center, 3.5f, 3.5f), mBrush.Get());
    mBrush->SetColor(D2D1::ColorF(0xffffff));
    mContext->DrawEllipse(ring, mBrush.Get(), 1.75f);
    mContext->FillEllipse(D2D1::Ellipse(center, 2.25f, 2.25f), mBrush.Get());

    drawTargets(player, camera, center, radius);

    // 視線の水平角に合わせて方位目盛りを流す
    const auto forward  = camera.getForward();
    const float heading = XMConvertToDegrees(std::atan2(forward.x, forward.z));
    const int degree    = static_cast<int>(std::round(heading));

    // 方位目盛りの描画(5度間隔)
    for(int mark = degree - 30; mark <= degree + 30; ++mark)
    {
        if(mark % 5) continue;

        const float x = center.x + (mark - heading) * 6;
        if(std::abs(x - center.x) < 31) continue;

        mBrush->SetColor(D2D1::ColorF(0xdcf8ff, 0.8f));
        mContext->DrawLine({x, 32}, {x, mark % 15 == 0 ? 44.0f : 38.0f}, mBrush.Get());
    }

    wchar_t bearing[8];
    swprintf_s(bearing, L"%03d", (degree + 360) % 360);
    mBrush->SetColor(D2D1::ColorF(0x07111c, 0.8f));
    mContext->FillRectangle({center.x - 25, 22, center.x + 25, 49}, mBrush.Get());
    mBrush->SetColor(D2D1::ColorF(0xdafaff));
    mContext->DrawText(bearing, 3, mFormat.Get(), D2D1::RectF(center.x - 14, 25, center.x + 24, 49), mBrush.Get());
    mContext->DrawLine({center.x - 25, 49}, {center.x + 25, 49}, mBrush.Get(), 2);

    // ブースト残量とフレアの再使用時間
    const auto label = [&](float x, float y, const wchar_t* value, UINT color)
    {
        const float half = 4.8f * wcslen(value);
        mBrush->SetColor(D2D1::ColorF(0x07111c, 0.85f));
        mContext->FillRectangle({x - half - 8, y - 2, x + half + 8, y + 21}, mBrush.Get());
        mBrush->SetColor(D2D1::ColorF(color));
        mContext->DrawText(value, static_cast<UINT32>(wcslen(value)), mFormat.Get(),
            D2D1::RectF(x - half, y, x + half + 6, y + 24), mBrush.Get());
    };

    const float base = size.height - 26;
    const UINT fuel  = player.boostEmpty() ? 0xff9550 : 0x62eaff;
    mBrush->SetColor(D2D1::ColorF(0x112535));
    mContext->FillRectangle({center.x - 115, base, center.x + 115, base + 7}, mBrush.Get());
    mBrush->SetColor(D2D1::ColorF(fuel));
    mContext->FillRectangle({center.x - 115, base, center.x - 115 + 230 * player.boostCharge(), base + 7}, mBrush.Get());
    label(center.x, base - 64, player.boostEmpty() ? L"BOOST / RELEASE SHIFT" : L"BOOST", fuel);

    wchar_t flare[32] = L"Q  FLARE READY";
    if(player.flareActive()) swprintf_s(flare, L"Q  FLARE ACTIVE");
    else if(player.flareDelay() > 0) swprintf_s(flare, L"Q  FLARE %.1fs", player.flareDelay());
    label(size.width - 122, base - 92, flare, player.flareActive() ? 0xffcc60 : 0xbceffd);

    // 警告と捕捉状態
    if(Display::EffectSystem::incomingMissile(player)) label(center.x, 100, L"MISSILE  /  Q FLARE", 0xff5840);
    if(player.hasLock()) label(center.x, center.y + radius + 52, L"LOCK ON", 0x62ffc2);
    else if(player.isTracking()) label(center.x, center.y + radius + 52, L"TRACKING", 0x76eaff);
    else if(player.usesMissiles()) label(center.x, center.y + radius + 52, L"NO LOCK", 0xffbc60);

    if(player.usesMissiles())
    {
        label(157, base - 48, L"F  /  HOMING MISSILE", 0xbceffd);
        wchar_t status[32] = L"READY";
        if(player.missileDelay() > 0) swprintf_s(status, L"RELOAD  %.1fs", player.missileDelay());
        label(size.width - 157, base - 48, status, player.missileDelay() > 0 ? 0xffbc60 : 0x62ffc2);
        return;
    }

    const float reload     = player.reloadSeconds();
    const float width      = (std::min)(292.0f, center.x - 30.0f);
    const float bottom     = size.height - 20.0f;
    const float top        = bottom - 68.0f;
    const UINT accent      = reload > 0 ? 0xffb450 : 0xbceffd;
    constexpr int capacity = Scene::Character::ROUNDS_PER_WING;
    const auto drawWing    = [&](float left, const wchar_t* name, int rounds)
    {
        const float right = left + width;
        mBrush->SetColor(D2D1::ColorF(0x07111c, 0.72f));
        mContext->FillRectangle({left, top, right, bottom}, mBrush.Get());
        mBrush->SetColor(D2D1::ColorF(accent, 0.8f));
        mContext->DrawLine({left, top}, {right, top}, mBrush.Get());
        const float edge = left < center.x ? right : left;
        mContext->DrawLine({edge, top}, {edge, top + 20}, mBrush.Get(), 3);

        const auto text = [&](float x, float y, const wchar_t* label, UINT color)
        {
            mBrush->SetColor(D2D1::ColorF(color));
            mContext->DrawText(label, static_cast<UINT32>(wcslen(label)), mFormat.Get(),
                D2D1::RectF(x, y, right, y + 24), mBrush.Get());
        };
        text(left + 14, top + 10, name, accent);
        wchar_t count[24];
        swprintf_s(count, L"%02d / %02d", rounds, capacity);
        text(right - 82, top + 10, count, 0xffffff);

        // 1 目盛りを 1 発に対応させ、左右の翼の残弾を個別に表示する
        const float step = (width - 28.0f) / capacity;

        for(int i = 0; i < capacity; ++i)
        {
            const float x = left + 14 + i * step;
            mBrush->SetColor(D2D1::ColorF(i < rounds ? accent : 0x30475c));
            mContext->FillRectangle(D2D1::RectF(x, top + 40, x + step - (i % 5 == 4 ? 2 : 0.8f), top + 51), mBrush.Get());
        }

        if(reload > 0)
        {
            wchar_t timer[24];
            swprintf_s(timer, L"RELOAD  %.1f s", std::ceil(reload * 10.0f) / 10.0f);
            mBrush->SetColor(D2D1::ColorF(0x061423, 0.9f));
            mContext->FillRectangle(D2D1::RectF(left, top - 28, left + 156, top), mBrush.Get());
            text(left + 14, top - 25, timer, accent);
        }
    };
    drawWing(20, L"L  /  LASER MG", player.leftAmmo());
    drawWing(size.width - width - 20, L"R  /  LASER MG", player.rightAmmo());
}

// -------------------------------------------------------------------
// 画面情報の描画
// -------------------------------------------------------------------
void FrameOverlay::draw(const Scene::Camera& view, const RenderSettings& settings, const Scene::Character* player)
{
    if(!mFormat) return;

    mContext->BeginDraw();
    if(player && player->isFlightTarget()) drawFlightHud(*player, view);

    if(!Input::isFlightMouseLocked() || mFlightDebug)
    {
        // 計測情報は表示する時だけ取得
        const float fps          = FrameController::getCurrentFps();
        const uint64_t triangles = Display::SceneRenderer::getTriangleCount();
        const auto& position     = view.getPosition();

        wchar_t rate[32] = L"--";
        if(fps > 0.0f) swprintf_s(rate, L"%.1f", fps);
        wchar_t stats[128];
        swprintf_s(stats, L"FPS  %ls    POLYGONS  %llu", rate, triangles);
        wchar_t camera[192];
        swprintf_s(camera, L"CAM  X %.2f   Y %.2f   Z %.2f", position.x, position.y, position.z);

        // 等幅フォントに合わせ、座標の桁数が増えても背景を広げる
        const float right = 40.0f + 9.5f * static_cast<float>((std::max)(wcslen(stats), wcslen(camera)));

        mBrush->SetColor(D2D1::ColorF(0x08121e, 0.82f));
        mContext->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(14, 14, right, 78), 6, 6), mBrush.Get());
        mBrush->SetColor(D2D1::ColorF(TEXT_COLOR));
        mContext->DrawText(stats, static_cast<UINT32>(wcslen(stats)), mFormat.Get(),
            D2D1::RectF(27, 22, right, 46), mBrush.Get());
        mContext->DrawText(camera, static_cast<UINT32>(wcslen(camera)), mFormat.Get(),
            D2D1::RectF(27, 46, right, 74), mBrush.Get());
        drawPanel(settings);
    }

    if(FAILED(mContext->EndDraw()))
    {
        DUMP(L"計測値の描画に失敗しました");
        mFormat.Reset();
    }
}
