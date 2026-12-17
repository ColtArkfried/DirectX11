#include "../Common.h"
#include "../Utility.h"
#include "../Device.h"
#include <windowsx.h>

namespace
{
    bool pendingClick      = false;
    bool leftClick         = false;
    XMFLOAT2 clickPosition = {};
    HWND flightWindow      = nullptr;
    bool cursorMode        = false;
    bool altPressed        = false;
    HWND lookWindow        = nullptr;
    POINT lookCenter       = {}; // 視点操作中の基準位置（スクリーン座標）
    POINT savedCursor      = {}; // 視点操作を開始した位置

    // -------------------------------------------------------------------
    // 視点操作の終了
    // -------------------------------------------------------------------
    void endLook(bool restorePosition)
    {
        if(!lookWindow) return;

        // 視点操作を終え、必要に応じてカーソル位置を戻す
        lookWindow = nullptr;
        ClipCursor(nullptr);
        if(restorePosition) SetCursorPos(savedCursor.x, savedCursor.y);
        ShowCursor(TRUE);
    }

    // -------------------------------------------------------------------
    // 視点操作の開始
    // -------------------------------------------------------------------
    void beginLook(HWND window)
    {
        if(lookWindow || GetForegroundWindow() != window || GetCapture() != window) return;

        RECT client  = {};
        POINT origin = {};
        if(!GetClientRect(window, &client) || IsRectEmpty(&client) ||
           !ClientToScreen(window, &origin) || !GetCursorPos(&savedCursor)) return;
        OffsetRect(&client, origin.x, origin.y);
        if(!ClipCursor(&client)) return;

        lookWindow = window;
        ShowCursor(FALSE);
        lookCenter = {(client.left + client.right) / 2, (client.top + client.bottom) / 2};

        // ウィンドウが画面からはみ出している場合は実際の移動先を基準にする
        if(!SetCursorPos(lookCenter.x, lookCenter.y) || !GetCursorPos(&lookCenter)) endLook(false);
    }
}

// -------------------------------------------------------------------
// スタティックメンバー
// -------------------------------------------------------------------
std::array<bool, Input::KEY_SIZE> Input::mPendingKeys  = {false};
std::array<bool, Input::KEY_SIZE> Input::mCurrentKeys  = {false};
std::array<bool, Input::KEY_SIZE> Input::mPreviousKeys = {false};

std::array<bool, static_cast<size_t>(MouseButton::eCount)> Input::mPendingMouseButtons = {false};
std::array<bool, static_cast<size_t>(MouseButton::eCount)> Input::mCurrentMouseButtons = {false};
std::array<bool, static_cast<size_t>(MouseButton::eCount)> Input::mPreviousMouseButtons = {false};

XMFLOAT2 Input::mMousePos         = {0.0f, 0.0f};
XMFLOAT2 Input::mPreviousMousePos = {0.0f, 0.0f};
XMFLOAT2 Input::mMouseDelta       = {0.0f, 0.0f};
float Input::mMouseWheelDelta     = 0.0f;
float Input::mTempWheelDelta      = 0.0f;

// -------------------------------------------------------------------
// 飛行操作用のウィンドウ設定
// -------------------------------------------------------------------
void Input::enableFlightMouse(HWND window)
{
    flightWindow = window;
    cursorMode   = false;
    altPressed   = false;
}

// -------------------------------------------------------------------
// 飛行操作中のマウス固定判定
// -------------------------------------------------------------------
bool Input::isFlightMouseLocked()
{
    return flightWindow && !cursorMode;
}

// -------------------------------------------------------------------
// カーソル操作モードの判定
// -------------------------------------------------------------------
bool Input::isCursorMode()
{
    return flightWindow && cursorMode;
}

// -------------------------------------------------------------------
// キーボードとマウスのメッセージ処理
// -------------------------------------------------------------------
bool Input::handleMessage(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch(msg)
    {
        // キーボードメッセージ
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
        // Alt 単独の押下だけを記録し、リピートや Alt+Tab は除外する
        if(flightWindow && !(lParam & (1L << 30))) altPressed = wParam == VK_MENU;
        if(msg == WM_SYSKEYDOWN && wParam == VK_F4) return false;

        if(wParam < KEY_SIZE)
        {
            Input::mPendingKeys[wParam] = true;
        }

        return true;

        case WM_KEYUP:
        case WM_SYSKEYUP:
        if(wParam == VK_MENU && altPressed)
        {
            altPressed   = false;
            cursorMode   = !cursorMode;
            pendingClick = false;
            mPendingMouseButtons.fill(false);
            mTempWheelDelta = 0;
            endLook(true);
            if(GetCapture() == hWnd) ReleaseCapture();
        }

        if(wParam < KEY_SIZE)
        {
            Input::mPendingKeys[wParam] = false;
        }

        return true;

        // マウス移動メッセージ
        case WM_MOUSEMOVE:
        {
            // クライアント領域の左上原点の座標を取得
            float x = static_cast<float>(static_cast<short>(LOWORD(lParam)));
            float y = static_cast<float>(static_cast<short>(HIWORD(lParam)));
            Input::mMousePos = XMFLOAT2(x, y);
            return true;
        }

        // ダブルクリックの2回目も押下として扱う
        case WM_LBUTTONDOWN:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONDBLCLK:
        {
            if(GetCapture() != hWnd) SetCapture(hWnd);
            const bool right  = msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK;
            const bool left   = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK;
            const auto button = right ? MouseButton::eRight : left ? MouseButton::eLeft : MouseButton::eMiddle;
            mPendingMouseButtons[static_cast<size_t>(button)] = true;

            // ボタンを離しても押した位置を参照できるようにする
            if(left)
            {
                pendingClick  = true;
                clickPosition = {static_cast<float>(GET_X_LPARAM(lParam)), static_cast<float>(GET_Y_LPARAM(lParam))};
            }

            if(right && !flightWindow) beginLook(hWnd);
            return true;
        }

        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP:
        {
            const auto button = msg == WM_RBUTTONUP ? MouseButton::eRight :
                msg == WM_LBUTTONUP ? MouseButton::eLeft : MouseButton::eMiddle;
            mPendingMouseButtons[static_cast<size_t>(button)] = false;
            if(isFlightMouseLocked() && lookWindow) return true;
            if(button == MouseButton::eRight) endLook(true);

            // 同時押し中は最後のボタンが離れるまでキャプチャを保つ
            for(bool down : mPendingMouseButtons)
            {
                if(down) return true;
            }

            if(GetCapture() == hWnd) ReleaseCapture();
            return true;
        }

        // 他のウィンドウに切り替えたときはカーソルを移動させずに解除する
        case WM_KILLFOCUS:
        case WM_MOVE:
        case WM_SIZE:
        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
        case WM_DESTROY:
        if((msg == WM_MOVE || msg == WM_SIZE) && !lookWindow) break;
        if(msg == WM_DESTROY && flightWindow == hWnd) enableFlightMouse(nullptr);

        if(msg == WM_KILLFOCUS)
        {
            altPressed = false;
            mPendingKeys.fill(false);
            mTempWheelDelta = 0;
        }

        if(msg != WM_CAPTURECHANGED || mPendingMouseButtons[static_cast<size_t>(MouseButton::eLeft)])
        {
            pendingClick = false;
        }

        endLook(false);
        mPendingMouseButtons.fill(false);
        if(msg != WM_CAPTURECHANGED && GetCapture() == hWnd) ReleaseCapture();
        break;

        // マウスホイール
        case WM_MOUSEWHEEL:
        Input::mTempWheelDelta += static_cast<float>(GET_WHEEL_DELTA_WPARAM(wParam)) / WHEEL_DELTA;
        return true;

        default:
        break;
    }

    return false;
}

// -------------------------------------------------------------------
// 入力状態の更新
// -------------------------------------------------------------------
void Input::update(void)
{
    // 移動量の計算
    Input::mMouseDelta.x     = Input::mMousePos.x - Input::mPreviousMousePos.x;
    Input::mMouseDelta.y     = Input::mMousePos.y - Input::mPreviousMousePos.y;
    Input::mPreviousMousePos = Input::mMousePos;

    // フォーカス復帰後も操縦モードのときだけ中央に固定する
    if(isFlightMouseLocked() && !lookWindow && GetForegroundWindow() == flightWindow && !IsIconic(flightWindow))
    {
        SetCapture(flightWindow);
        beginLook(flightWindow);
        if(!lookWindow && GetCapture() == flightWindow) ReleaseCapture();
    }

    // カーソルの自由移動を操縦に反映しない
    if(flightWindow && !lookWindow) mMouseDelta = {};

    // 中央に戻したときの移動通知を視点操作に含めない
    if(lookWindow)
    {
        POINT cursor = {};
        mMouseDelta = {};

        if(GetCapture() != lookWindow || GetForegroundWindow() != lookWindow || !GetCursorPos(&cursor))
        {
            handleMessage(lookWindow, WM_CANCELMODE, 0, 0);
        }

        else if(cursor.x != lookCenter.x || cursor.y != lookCenter.y)
        {
            mMouseDelta = {static_cast<float>(cursor.x - lookCenter.x), static_cast<float>(cursor.y - lookCenter.y)};
            if(!SetCursorPos(lookCenter.x, lookCenter.y)) handleMessage(lookWindow, WM_CANCELMODE, 0, 0);
        }
    }

    // ホイール回転量の適用とクリア
    Input::mMouseWheelDelta = Input::mTempWheelDelta;
    Input::mTempWheelDelta  = 0.0f;

    // 前フレームを保存してからメッセージで受け取った状態を確定する
    Input::mPreviousKeys         = Input::mCurrentKeys;
    Input::mPreviousMouseButtons = Input::mCurrentMouseButtons;
    leftClick                    = pendingClick;
    pendingClick                 = false;
    mCurrentKeys                 = mPendingKeys;
    mCurrentMouseButtons         = mPendingMouseButtons;
}

// -------------------------------------------------------------------
// キーの押下判定
// -------------------------------------------------------------------
bool Input::isKeyDown(int vKey)
{
    if(vKey < 0 || vKey >= KEY_SIZE) return false;
    return Input::mCurrentKeys[vKey];
}

// -------------------------------------------------------------------
// キーを押した瞬間の判定
// -------------------------------------------------------------------
bool Input::isKeyTrigger(int vKey)
{
    if(vKey < 0 || vKey >= KEY_SIZE) return false;

    // 「今フレーム押されていて」かつ「前フレームは押されていなかった」
    return Input::mCurrentKeys[vKey] && !Input::mPreviousKeys[vKey];
}

// -------------------------------------------------------------------
// キーを離した瞬間の判定
// -------------------------------------------------------------------
bool Input::isKeyRelease(int vKey)
{
    if(vKey < 0 || vKey >= KEY_SIZE) return false;

    // 「今フレーム押されていなくて」かつ「前フレームは押されていた」
    return !Input::mCurrentKeys[vKey] && Input::mPreviousKeys[vKey];
}

// -------------------------------------------------------------------
// マウスボタンの押下判定
// -------------------------------------------------------------------
bool Input::isMouseDown(MouseButton button)
{
    size_t idx = static_cast<size_t>(button);
    return Input::mCurrentMouseButtons[idx];
}

// -------------------------------------------------------------------
// マウスボタンを押した瞬間の判定
// -------------------------------------------------------------------
bool Input::isMouseTrigger(MouseButton button)
{
    size_t idx = static_cast<size_t>(button);
    if(button == MouseButton::eLeft) return leftClick;
    return Input::mCurrentMouseButtons[idx] && !Input::mPreviousMouseButtons[idx];
}

// -------------------------------------------------------------------
// マウスボタンを離した瞬間の判定
// -------------------------------------------------------------------
bool Input::isMouseRelease(MouseButton button)
{
    size_t idx = static_cast<size_t>(button);
    return !Input::mCurrentMouseButtons[idx] && Input::mPreviousMouseButtons[idx];
}

// -------------------------------------------------------------------
// 左クリック時の座標取得
// -------------------------------------------------------------------
XMFLOAT2 Input::getLeftClickPosition(void)
{
    return clickPosition;
}

// -------------------------------------------------------------------
// マウス座標の取得
// -------------------------------------------------------------------
XMFLOAT2 Input::getMousePosition(void)
{
    return Input::mMousePos;
}

// -------------------------------------------------------------------
// マウス移動量の取得
// -------------------------------------------------------------------
XMFLOAT2 Input::getMouseDelta(void)
{
    return Input::mMouseDelta;
}

// -------------------------------------------------------------------
// ホイール回転量の取得
// -------------------------------------------------------------------
float Input::getMouseWheelDelta(void)
{
    return Input::mMouseWheelDelta;
}
