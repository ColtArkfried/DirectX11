#include "../Scene.h"
#include "../Control.h"
#include "../Device.h"

#include <cstdint>

using Device::DirectXManager;

std::unordered_map<WString, TexturePtr> ResourceCache::mTextures;
std::unordered_map<WString, TexturePtr> ResourceCache::mCubeTextures;
std::unordered_map<WString, ShaderPtr>  ResourceCache::mShaders;

namespace
{
    // -------------------------------------------------------------------
    // 読み込みに成功したものだけをキャッシュする
    // -------------------------------------------------------------------
    template<typename Create>
    TexturePtr loadTexture(std::unordered_map<WString, TexturePtr>& cache,
        const WString& key, Create create)
    {
        auto it = cache.find(key);
        if(it != cache.end())
        {
            return it->second;
        }

        auto texture = std::make_shared<TEXTURE>();
        if(!create(texture->pView.GetAddressOf()))
        {
            return nullptr;
        }

        cache.emplace(key, texture);
        return texture;
    }
}

// -------------------------------------------------------------------
// テクスチャの取得
// -------------------------------------------------------------------
TexturePtr ResourceCache::acquireTexture(const WString& path, UINT maxSize, bool srgb)
{
    // 同じ画像でも読み込み解像度が異なる場合は別に保持する
    const WString key = path + L"|" + std::to_wstring(maxSize) + (srgb ? L"|srgb" : L"|linear");
    return loadTexture(mTextures, key, [&](ID3D11ShaderResourceView** out)
    {
        return DirectXManager::createTexture(path, out, maxSize, srgb);
    });
}

// -------------------------------------------------------------------
// キューブマップの取得
// -------------------------------------------------------------------
TexturePtr ResourceCache::acquireCubeTexture(const WString& path)
{
    return loadTexture(mCubeTextures, path, [&](ID3D11ShaderResourceView** out)
    {
        return DirectXManager::createCubeTexture(path, out);
    });
}

// -------------------------------------------------------------------
// シェーダーの取得
// -------------------------------------------------------------------
ShaderPtr ResourceCache::acquireShader(const WString& hlslPath, const D3D11_INPUT_ELEMENT_DESC* layout, UINT count)
{
    // 同じHLSLでも、頂点レイアウトが違えば InputLayout が違うので別のシェーダーとして持つ
    // (レイアウトの配列はクラスごとに1つなので、そのアドレスを識別子にする)
    const WString key = hlslPath + L"|" + std::to_wstring(reinterpret_cast<uintptr_t>(layout));

    auto it = mShaders.find(key);
    if(it != mShaders.end())
    {
        return it->second;
    }

    auto shader = std::make_shared<SHADER_RESOURCE>();
    if(!DirectXManager::createShader(hlslPath, layout, count,
       shader->pVS.GetAddressOf(),
       shader->pPS.GetAddressOf(),
       shader->pLayout.GetAddressOf()))
    {
        return nullptr;
    }

    mShaders[key] = shader;
    return shader;
}

// -------------------------------------------------------------------
// 未使用リソースの解放
// -------------------------------------------------------------------
void ResourceCache::releaseUnused(void)
{
    // キャッシュだけが保持しているリソースを解放する
    const auto unused = [](const auto& entry) { return entry.second.use_count() == 1; };
    std::erase_if(mTextures, unused);
    std::erase_if(mCubeTextures, unused);
    std::erase_if(mShaders, unused);
}

// -------------------------------------------------------------------
// キャッシュの解放
// -------------------------------------------------------------------
void ResourceCache::cleanup(void)
{
    mTextures.clear();
    mCubeTextures.clear();
    mShaders.clear();
}
