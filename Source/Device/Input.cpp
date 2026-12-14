#include "../Common.h"
#include "../Utility.h"
#include "Input.h"
#include <windowsx.h>
using namespace Device;

namespace
{
    bool pendingClick = false;
    bool leftClick = false;
    XMFLOAT2 clickPosition = {};
    HWND lookWindow = nullptr;
    POINT lookCenter = {}; // 視点操作中の基準位置（スクリーン座標）
    POINT savedCursor = {}; // 右ボタンを押した位置

    void endLook(bool restorePosition)
    {
        if(!lookWindow) return;
        lookWindow = nullptr;
        ClipCursor(nullptr);
        if(restorePosition) SetCursorPos(savedCursor.x, savedCursor.y);
        ShowCursor(TRUE);
    }

    void beginLook(HWND window)
    {
        if(lookWindow || GetForegroundWindow() != window || GetCapture() != window) return;

        RECT client = {};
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
std::array<bool, Input::KEY_SIZE> Input::mPendingKeys = {false};
std::array<bool, Input::KEY_SIZE> Input::mCurrentKeys = {false};
std::array<bool, Input::KEY_SIZE> Input::mPreviousKeys = {false};

std::array<bool, static_cast<size_t>(MouseButton::eCount)> Input::mPendingMouseButtons = {false};
std::array<bool, static_cast<size_t>(MouseButton::eCount)> Input::mCurrentMouseButtons = {false};
std::array<bool, static_cast<size_t>(MouseButton::eCount)> Input::mPreviousMouseButtons = {false};

XMFLOAT2 Input::mMousePos = {0.0f, 0.0f};
XMFLOAT2 Input::mPreviousMousePos = {0.0f, 0.0f};
XMFLOAT2 Input::mMouseDelta = {0.0f, 0.0f};
float Input::mMouseWheelDelta = 0.0f;
float Input::mTempWheelDelta = 0.0f;

bool Input::handleMessage(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch(msg)
    {
        // キーボードメッセージ
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
        if(wParam < KEY_SIZE)
        {
            Input::mPendingKeys[wParam] = true;
        }
        return true;

        case WM_KEYUP:
        case WM_SYSKEYUP:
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
            SetCapture(hWnd);
            const bool right = msg == WM_RBUTTONDOWN || msg == WM_RBUTTONDBLCLK;
            const bool left = msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK;
            const auto button = right ? MouseButton::eRight : left ? MouseButton::eLeft : MouseButton::eMiddle;
            mPendingMouseButtons[static_cast<size_t>(button)] = true;
            if(left)
            {
                pendingClick = true;
                clickPosition = {static_cast<float>(GET_X_LPARAM(lParam)), static_cast<float>(GET_Y_LPARAM(lParam))};
            }
            if(right) beginLook(hWnd);
            return true;
        }

        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP:
        {
            const auto button = msg == WM_RBUTTONUP ? MouseButton::eRight :
                msg == WM_LBUTTONUP ? MouseButton::eLeft : MouseButton::eMiddle;
            mPendingMouseButtons[static_cast<size_t>(button)] = false;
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
        if(msg == WM_KILLFOCUS)
        {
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

void Input::update(void)
{
    // 移動量の計算
    Input::mMouseDelta.x = Input::mMousePos.x - Input::mPreviousMousePos.x;
    Input::mMouseDelta.y = Input::mMousePos.y - Input::mPreviousMousePos.y;
    Input::mPreviousMousePos = Input::mMousePos;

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
    Input::mTempWheelDelta = 0.0f;

    // 前フレームを保存してからメッセージで受け取った状態を確定する
    Input::mPreviousKeys = Input::mCurrentKeys;
    Input::mPreviousMouseButtons = Input::mCurrentMouseButtons;
    leftClick = pendingClick;
    pendingClick = false;
    mCurrentKeys = mPendingKeys;
    mCurrentMouseButtons = mPendingMouseButtons;
}

// キーボード判定
bool Input::isKeyDown(int vKey)
{
    if(vKey < 0 || vKey >= KEY_SIZE) return false;
    return Input::mCurrentKeys[vKey];
}

bool Input::isKeyTrigger(int vKey)
{
    if(vKey < 0 || vKey >= KEY_SIZE) return false;
    // 「今フレーム押されていて」かつ「前フレームは押されていなかった」
    return Input::mCurrentKeys[vKey] && !Input::mPreviousKeys[vKey];
}

bool Input::isKeyRelease(int vKey)
{
    if(vKey < 0 || vKey >= KEY_SIZE) return false;
    // 「今フレーム押されていなくて」かつ「前フレームは押されていた」
    return !Input::mCurrentKeys[vKey] && Input::mPreviousKeys[vKey];
}

// マウスボタン判定
bool Input::isMouseDown(MouseButton button)
{
    size_t idx = static_cast<size_t>(button);
    return Input::mCurrentMouseButtons[idx];
}

bool Input::isMouseTrigger(MouseButton button)
{
    size_t idx = static_cast<size_t>(button);
    if(button == MouseButton::eLeft) return leftClick;
    return Input::mCurrentMouseButtons[idx] && !Input::mPreviousMouseButtons[idx];
}

bool Input::isMouseRelease(MouseButton button)
{
    size_t idx = static_cast<size_t>(button);
    return !Input::mCurrentMouseButtons[idx] && Input::mPreviousMouseButtons[idx];
}

// マウス座標取得
XMFLOAT2 Input::getLeftClickPosition(void)
{
    return clickPosition;
}

XMFLOAT2 Input::getMousePosition(void)
{
    return Input::mMousePos;
}

XMFLOAT2 Input::getMouseDelta(void)
{
    return Input::mMouseDelta;
}

float Input::getMouseWheelDelta(void)
{
    return Input::mMouseWheelDelta;
}
