#pragma once
#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <string>
#include <system_error>
#include <unordered_map>
#include <vector>

// -------------------------------------------------------------------
// namespace Ark::Utility;
//
// テクスチャパス解決(インスタンスを作らず、メソッドを直接呼ぶ)
//   Assimpが返すテクスチャパスは「モデルを作った人の環境」のパスなので、
//   そのままでは実行環境で開けないことが多い。
//   実在するファイルを探し出して、使えるパスにして返す。
//
//   フォルダ構成の規約(アセットのルートはどこか等)はここでは持たない。
//   探索の起点(searchRoot)は呼び出し側が決めて渡す。
//
// 解決の順番
//   1. 絶対パス / モデル基準の相対パスとして、そのまま存在するか
//   2. searchRoot(と追加の検索先)配下を再帰的に探し、
//      ファイル名(拡張子違いも可)で一致させる
// -------------------------------------------------------------------
namespace Ark
{
    namespace Utility
    {
        class TexturePathResolver
        {
        public:

            // -------------------------------------------------------------------
            // Assimpが返したUTF-8のテクスチャパスを、実在するファイルパスに解決する
            //   modelFile : テクスチャを使うモデルのファイルパス(相対パスの基準になる)
            //   searchRoot: ファイル名検索の起点(例: アセットのルートフォルダ)
            //               空ならモデルのあるフォルダを起点にする
            //   見つからなければ空文字を返す
            // -------------------------------------------------------------------
            static std::wstring resolve(const std::filesystem::path& modelFile,
                                        const std::filesystem::path& searchRoot,
                                        const char* rawUtf8)
            {
                namespace fs = std::filesystem;

                if(rawUtf8 == nullptr || *rawUtf8 == '\0') return L"";

                fs::path modelDir = modelFile.parent_path();
                if(modelDir.empty()) modelDir = L".";

                fs::path root = searchRoot.empty() ? modelDir : searchRoot;

                // 区切り文字を '/' に揃えてからUTF-8として解釈する
                // (UTF-8の多バイト文字に 0x5C は含まれないので、置換しても壊れない)
                std::string s(rawUtf8);
                std::replace(s.begin(), s.end(), '\\', '/');
                fs::path raw(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));

                std::error_code ec;

                // 1. そのままのパスで存在するか(絶対パスならそのまま、相対ならモデル基準)
                fs::path direct = raw.is_absolute() ? raw : (modelDir / raw);
                if(fs::is_regular_file(direct, ec))
                {
                    return direct.lexically_normal().wstring();
                }

                // 2. ファイル名で検索(拡張子違いも許容)
                return findByStem(root, raw.stem().wstring(), raw.extension().wstring());
            }

            // -------------------------------------------------------------------
            // searchRoot 配下から、拡張子を除いたファイル名(stem)で画像を探す(拡張子違いも可)
            //   モデルにテクスチャの指定が無い時に、規約の名前(モデル名など)から補う用途にも使える
            //   preferredExt を指定すると、同じ拡張子のファイルを優先する
            //   見つからなければ空文字を返す
            // -------------------------------------------------------------------
            static std::wstring findByStem(const std::filesystem::path& searchRoot,
                                           const std::wstring& stem,
                                           const std::wstring& preferredExt = L"")
            {
                namespace fs = std::filesystem;

                const ImageIndex& index = getIndex(searchRoot);

                auto it = index.find(toLower(stem));
                if(it == index.end()) return L"";

                // 同じ拡張子を優先し、なければ最初に見つかったものを使う
                const std::wstring ext = toLower(preferredExt);
                for(const fs::path& candidate : it->second)
                {
                    if(toLower(candidate.extension().wstring()) == ext)
                    {
                        return candidate.lexically_normal().wstring();
                    }
                }
                return it->second.front().lexically_normal().wstring();
            }

            // -------------------------------------------------------------------
            // 全モデル共通の検索先を追加(共有テクスチャ置き場など)
            // -------------------------------------------------------------------
            static void addSearchDir(const std::filesystem::path& dir)
            {
                mExtraDirs.push_back(dir);
                mIndexCache.clear();
            }

            // -------------------------------------------------------------------
            // 索引を破棄する(実行中にテクスチャファイルを追加した場合に呼ぶ)
            // -------------------------------------------------------------------
            static void clearCache(void)
            {
                mIndexCache.clear();
            }

        private:

            // クラスをインスタンス化せず関数を呼び出す設計のため削除
            TexturePathResolver(void) = delete;
            TexturePathResolver(const TexturePathResolver&) = delete;
            ~TexturePathResolver(void) = delete;
            TexturePathResolver& operator=(const TexturePathResolver&) = delete;

            // 「拡張子を除いた小文字のファイル名」→ 見つかったファイルの一覧
            typedef std::unordered_map<std::wstring, std::vector<std::filesystem::path>> ImageIndex;

            // -------------------------------------------------------------------
            // 小文字に変換
            // -------------------------------------------------------------------
            static std::wstring toLower(std::wstring s)
            {
                std::transform(s.begin(), s.end(), s.begin(),
                               [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                return s;
            }

            // -------------------------------------------------------------------
            // 画像として扱う拡張子(使っているテクスチャローダーに合わせて調整する)
            // -------------------------------------------------------------------
            static bool isImageExt(const std::wstring& lowerExt)
            {
                static const wchar_t* exts[] =
                {
                    L".png", L".jpg", L".jpeg", L".bmp", L".tga", L".dds", L".tif", L".tiff"
                };
                for(const wchar_t* e : exts)
                {
                    if(lowerExt == e) return true;
                }
                return false;
            }

            // -------------------------------------------------------------------
            // 起点フォルダごとの索引を返す(なければ作る)
            // -------------------------------------------------------------------
            static const ImageIndex& getIndex(const std::filesystem::path& root)
            {
                const std::wstring key = root.lexically_normal().wstring();

                auto it = mIndexCache.find(key);
                if(it != mIndexCache.end()) return it->second;

                ImageIndex index;
                scan(root, index);
                for(const std::filesystem::path& dir : mExtraDirs)
                {
                    scan(dir, index);
                }
                return mIndexCache.emplace(key, std::move(index)).first->second;
            }

            // -------------------------------------------------------------------
            // dir 配下の画像を再帰的に集めて index に登録する
            // -------------------------------------------------------------------
            static void scan(const std::filesystem::path& dir, ImageIndex& index)
            {
                namespace fs = std::filesystem;

                std::error_code ec;
                fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
                if(ec) return;

                for(const fs::recursive_directory_iterator end; it != end; it.increment(ec))
                {
                    if(ec) break;
                    if(!it->is_regular_file(ec)) continue;

                    const fs::path& p = it->path();
                    if(!isImageExt(toLower(p.extension().wstring()))) continue;

                    index[toLower(p.stem().wstring())].push_back(p);
                }
            }

            inline static std::vector<std::filesystem::path>           mExtraDirs;
            inline static std::unordered_map<std::wstring, ImageIndex> mIndexCache;
        };
    }
}
