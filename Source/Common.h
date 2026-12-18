// ------------------------------------------------------------------
// プログラム上で共通に扱う定義とヘッダーのインクルード
// ------------------------------------------------------------------
#pragma once

// ------------------------------------------------------------------
// 標準ライブラリインクルード
// ------------------------------------------------------------------
#include <cwchar>
#include <iostream>
#include <fstream>
#include <string>
#include <vector>
#include <array>
#include <map>
#include <unordered_map>
#include <new>
#include <cmath>
#include <algorithm>

#ifndef VC_EXTRALEAN
#define VC_EXTRALEAN
#endif
#include <windows.h>
#include <wrl/client.h>
#include <DirectXMath.h>

// デバッグ時にインクルード
#ifdef _DEBUG
    #ifndef _CRT_SECURE_CPP_OVERLOAD_STANDARD_NAMES
        #define _CRT_SECURE_CPP_OVERLOAD_STANDARD_NAMES
    #endif
    #ifndef _CRT_SECURE_CPP_OVERLOAD_STANDARD_NAMES_COUNT
        #define _CRT_SECURE_CPP_OVERLOAD_STANDARD_NAMES_COUNT
    #endif
    #include <crtdbg.h>
#endif

// ------------------------------------------------------------------
// 変数やクラス名の設定
// ------------------------------------------------------------------
typedef unsigned long  ulong;
typedef unsigned int   uint;
typedef unsigned short ushort;
typedef unsigned char  uchar;
typedef wchar_t        wchar;

typedef std::wstring             WString;
typedef std::string              String;
typedef std::vector<std::string> StringStack;


// ------------------------------------------------------------------
// マクロ関連
// ------------------------------------------------------------------
#define DELETE_OBJ(p){ if(p){ delete   (p); (p)=nullptr; } }
#define DELETE_ARY(p){ if(p){ delete[] (p); (p)=nullptr; } }
#define RELEASE(p){    if(p){ (p)->Release(); (p)=nullptr; } }

// ------------------------------------------------------------------
// 常に使用するネームスペース
// ------------------------------------------------------------------
namespace Ark {}

using namespace std;
using namespace Ark;
using namespace Microsoft;
using namespace DirectX;
using Microsoft::WRL::ComPtr;

// ------------------------------------------------------------------
// デバッグ時
// ------------------------------------------------------------------
#ifdef _DEBUG

    // ------------------------------------------------------------------
    // メモリーリークチェック
    // ------------------------------------------------------------------
    inline void _leakcheck(void)
    {
        _CrtSetDbgFlag(_CRTDBG_LEAK_CHECK_DF | _CRTDBG_ALLOC_MEM_DF);
    }

    // ------------------------------------------------------------------
    // ログを出す
    // ------------------------------------------------------------------
    template<typename... Args>
    inline void _dump(const wchar_t* fmt, Args... args)
    {
        const int length = _scwprintf(fmt, args...);
        if(length < 0) return;

        WString message(length + 1, L'\0');
        if(swprintf_s(message.data(), message.size(), fmt, args...) < 0) return;
        message[length] = L'\n';
        OutputDebugStringW(message.c_str());
    }

    // ------------------------------------------------------------------
    // その場でプログラムを停止させてメッセージを出す
    // ------------------------------------------------------------------
    inline void _debugbreak(const wchar_t* view, const wchar_t* file, long line)
    {
        _dump(L"Error\n %ls (%ld)\n %ls", file, line, view);
        if(IsDebuggerPresent()) DebugBreak();
    }

    #define NEW new( _NORMAL_BLOCK, __FILE__, __LINE__ )
    #define LEAKCHECK _leakcheck
    #define DUMP      _dump
    #define DEBUGBREAK(x) _debugbreak(x,__FILEW__,__LINE__)


// ------------------------------------------------------------------
// リリース時
// ------------------------------------------------------------------
#else

    #define NEW new
    #define LEAKCHECK __noop
    #define DUMP      __noop
    #define DEBUGBREAK     __noop

#endif
