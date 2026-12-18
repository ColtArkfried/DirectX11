#pragma once
#include <d3d11.h>

// 継承元
#include "Model.h"

// -------------------------------------------------------------------
// namespace Ark::Scene;
// -------------------------------------------------------------------
namespace Ark
{
    namespace Scene
    {
        // -------------------------------------------------------------------
        // テクスチャモデル(位置・法線・UV)
        //
        // 生成: Control::ObjectManager::createObject<TextureModel>(L"ground");
        //   モデル  : Data/Assets/ground/model/ground.fbx
        //   シェーダー: Shader/Texture.hlsl
        // -------------------------------------------------------------------
        class TextureModel : public Model
        {
        public:

            TextureModel(void);
            virtual ~TextureModel(void) override;

            virtual void draw(const RenderContext& rc) override;

            // 頂点フォーマット(Control::ObjectManager::createObject が T::VERTEX として参照する)
            struct VERTEX
            {
                XMFLOAT3 position; // 位置座標
                XMFLOAT3 normal;   // 法線
                XMFLOAT2 uv;       // テクスチャ座標
            };

            // シェーダーパス
            static constexpr const wchar_t* SHADER_PATH = L"Shader/Texture.hlsl";

            // シェーダに送る頂点情報(Control::ObjectManager::createObject が T::VERTEX_INFO として参照する)
            static constexpr D3D11_INPUT_ELEMENT_DESC VERTEX_INFO[]
            {
                {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
            };
        };
    }
}
