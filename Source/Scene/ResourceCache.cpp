#include "ResourceCache.h"
#include "../Device/DirectXManager.h"

#include <cstdint>

using namespace Scene;
using Device::DirectXManager;

std::unordered_map<WString, TexturePtr> ResourceCache::mTextures;
std::unordered_map<WString, TexturePtr> ResourceCache::mCubeTextures;
std::unordered_map<WString, ShaderPtr>  ResourceCache::mShaders;

namespace
{
    // 読み込みに成功したものだけをキャッシュする
    TexturePtr loadTexture(std::unordered_map<WString, TexturePtr>& cache,
        const WString& path, bool (*create)(const WString&, ID3D11ShaderResourceView**))
    {
        auto it = cache.find(path);
        if(it != cache.end())
        {
            return it->second;
        }

        auto texture = std::make_shared<TEXTURE>();
        if(!create(path, texture->pView.GetAddressOf()))
        {
            return nullptr;
        }

        cache.emplace(path, texture);
        return texture;
    }
}

TexturePtr ResourceCache::acquireTexture(const WString& path)
{
    return loadTexture(mTextures, path, DirectXManager::createTexture);
}

TexturePtr ResourceCache::acquireCubeTexture(const WString& path)
{
    return loadTexture(mCubeTextures, path, DirectXManager::createCubeTexture);
}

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

void ResourceCache::releaseUnused(void)
{
    // キャッシュだけが保持しているリソースを解放する
    const auto unused = [](const auto& entry) { return entry.second.use_count() == 1; };
    std::erase_if(mTextures, unused);
    std::erase_if(mCubeTextures, unused);
    std::erase_if(mShaders, unused);
}

void ResourceCache::cleanup(void)
{
    mTextures.clear();
    mCubeTextures.clear();
    mShaders.clear();
}
