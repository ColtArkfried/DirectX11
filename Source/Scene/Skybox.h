#pragma once

#include <d3d11.h>

// 継承元
#include "BaseObject.h"
#include "../Control/ResourceCache.h"

// -------------------------------------------------------------------
// namespace Ark::Scene;
// -------------------------------------------------------------------
namespace Ark
{
    namespace Scene
    {
        // -------------------------------------------------------------------
        // 天球
        // -------------------------------------------------------------------
        class Skybox : public BaseObject
        {
        public:

            Skybox(void);
            virtual ~Skybox(void) override;

            virtual void setup(void) override;
            virtual void update(void) override;
            void draw(const RenderContext& context);
            virtual void cleanup(void) override;

            // キューブマップ(4x3の十字画像)のファイル名(Data/Assets/Skybox/texture/ からの相対)
            // setup の前でも後でも呼べる
            //   setup 前: 名前を覚えておき、setup で読み込む
            //   setup 後: その場で読み込んで差し替える(失敗した時は、今のテクスチャが残る)
            // ※Control::ObjectManager::createObject は生成と同時に setup を呼ぶので、
            //   SceneBuilder などから名前を渡す時は「setup 後」の呼び出しになる
            void bindEnvironment(ID3D11DeviceContext* context) const;
            bool setTextureName(const WString& name);

            // シェーダーパス
            static constexpr const wchar_t* SHADER_PATH = L"Shader/Skybox.hlsl";

            struct VERTEX
            {
                XMFLOAT3 position;
            };

            static constexpr D3D11_INPUT_ELEMENT_DESC VERTEX_INFO[] =
            {
                {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0}
            };

        private:

            static constexpr const wchar_t* ENVIRONMENT_SHADER_PATH = L"Shader/Environment.hlsl";

            // 指定された画像を取得し、成功したときだけ差し替える
            bool loadTexture(const WString& name);

            WString mTextureName;
            bool    mIsSetup = false; // setup が最後まで成功したか

            ComPtr<ID3D11Buffer>             mVertexBuffer;
            ComPtr<ID3D11Buffer>             mIndexBuffer;
            ComPtr<ID3D11Buffer>             mConstantBuffer;

            Control::TexturePtr mTexture;
            ComPtr<ID3D11ShaderResourceView> mDiffuse;  // 拡散反射用
            ComPtr<ID3D11ShaderResourceView> mSpecular; // 粗さ別の鏡面反射用

            Control::ShaderPtr  mShader;

            ComPtr<ID3D11DepthStencilState>  mDepthState;
            ComPtr<ID3D11RasterizerState>    mRasterizerState;
        };
    }
}
