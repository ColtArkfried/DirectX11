#pragma once

#include "../Common.h"
#include <d3d11.h>
#include <iterator>
#include <memory>

namespace Ark
{
    namespace Control
    {
        // テクスチャ(ComPtr は参照数を数えられないため、構造体で包む)
        struct TEXTURE
        {
            ComPtr<ID3D11ShaderResourceView> pView;
        };
        typedef std::shared_ptr<const TEXTURE> TexturePtr;

        // シェーダー
        struct SHADER_RESOURCE
        {
            ComPtr<ID3D11VertexShader> pVS;
            ComPtr<ID3D11PixelShader>  pPS;
            ComPtr<ID3D11InputLayout>  pLayout;
        };
        typedef std::shared_ptr<const SHADER_RESOURCE> ShaderPtr;

        // FBXの有無にかかわらず、必要な描画リソースだけを取得する
        class ResourceCache
        {
        public:

            ResourceCache(void) = delete;

            static TexturePtr acquireTexture(const WString& path, UINT maxSize = 0, bool srgb = true);
            static TexturePtr acquireCubeTexture(const WString& path);

            // -------------------------------------------------------------------
            // T は SHADER_PATH と静的な VERTEX_INFO 配列を持つ型
            // -------------------------------------------------------------------
            template<typename T>
            static ShaderPtr acquireShader(const WString& path = {})
            {
                return acquireShader(path.empty() ? T::SHADER_PATH : path, T::VERTEX_INFO,
                    static_cast<UINT>(std::size(T::VERTEX_INFO)));
            }

            static void releaseUnused(void);
            static void cleanup(void);

        private:

            static ShaderPtr acquireShader(const WString& path,
                const D3D11_INPUT_ELEMENT_DESC* layout, UINT count);

            // 同じ画像でも2Dとキューブマップは別のビューとして保持する
            static std::unordered_map<WString, TexturePtr> mTextures;
            static std::unordered_map<WString, TexturePtr> mCubeTextures;

            static std::unordered_map<WString, ShaderPtr>  mShaders;
        };
    }
}
