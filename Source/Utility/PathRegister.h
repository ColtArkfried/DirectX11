#pragma once
#include "../Common.h"

// -------------------------------------------------------------------
// namespace Ark::Utility;
// -------------------------------------------------------------------
namespace Ark
{
    namespace Utility
    {
        // コンテナの名前をつける
        typedef std::unordered_map<std::wstring, std::wstring> WStringMap;

        // -------------------------------------------------------------------
        // ファイルパス登録システム
        // -------------------------------------------------------------------
        class PathRegister
        {
        public:
            PathRegister(void) = delete;

            // -------------------------------------------------------------------
            // 登録
            // -------------------------------------------------------------------
            static bool set(const wchar_t* key, const wchar_t* path)
            {
                try
                {
                    if(key == nullptr || path == nullptr)
                    {
                        throw(L"エラー:引数が入力されていません");
                    }

                    // キーの重複チェック
                    auto it = mPathList.find(key);
                    if(it != mPathList.end())
                    {
                        throw(L"エラー:すでにキーが登録されています");
                    }

                    // ワイド文字列パスの存在チェック（ifstreamを使用）
                    std::ifstream check(path);
                    if(!check.is_open())
                    {
                        throw(L"エラー:ファイルが開けません(パスが存在しない可能性があります)");
                    }
                    check.close();

                    // マップに登録
                    mPathList[key] = path;
                }
                catch(const wchar_t* msg)
                {
                    // デバッグ時にメッセージを出す
                    DEBUGBREAK(msg);
                    return false;
                }

                return true;
            }

            // -------------------------------------------------------------------
            // 取り出す
            // -------------------------------------------------------------------
            static WString get(const wchar_t* key)
            {
                try
                {
                    if(key == nullptr)
                    {
                        throw(L"エラー:引数が入力されていません");
                    }

                    // キーが存在するか確認
                    auto it = mPathList.find(key);
                    if(it == mPathList.end())
                    {
                        throw(L"エラー:対応するパスが見つかりません");
                    }

                    return it->second; // 正常なパス文字列を返す
                }
                catch(const wchar_t* msg)
                {
                    // デバッグ時にメッセージを出す
                    DEBUGBREAK(msg);
                }

                return L""; // エラー時は空文字を返す
            }
        private:
            static WStringMap mPathList;
        };
    }

}
