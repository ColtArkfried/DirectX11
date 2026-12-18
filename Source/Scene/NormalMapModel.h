#pragma once
#include <cstddef>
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
        // 法線マップ付きモデル(位置・法線・UV・接線)
        //
        // 生成: Control::ObjectManager::createObject<NormalMapModel>(L"bricks");
        //   モデル    : Data/Assets/bricks/model/bricks.fbx
        //   シェーダー : Shader/NormalMap.hlsl
        //   法線マップ : マテリアルの TEX_NORMAL(スロット2)。無ければ、頂点の法線のまま描画する
        //
        // TextureModel との違いは、頂点に接線(tangent)を持つことだけ。
        // Control::ObjectManager が、頂点の型に tangent があれば接線を入れてくれる。
        // -------------------------------------------------------------------
        class NormalMapModel : public Model
        {
        public:

            NormalMapModel(void);
            virtual ~NormalMapModel(void) override;

            virtual void draw(const RenderContext& rc) override;

            // 頂点フォーマット(Control::ObjectManager::createObject が T::VERTEX として参照する)
            struct VERTEX
            {
                XMFLOAT3 position; // 位置座標
                XMFLOAT3 normal;   // 法線
                XMFLOAT2 uv;       // テクスチャ座標
                XMFLOAT3 tangent;  // 接線(法線マップ用)
            };

            // シェーダーパス
            static constexpr const wchar_t* SHADER_PATH = L"Shader/NormalMap.hlsl";

            // シェーダに送る頂点情報(Control::ObjectManager::createObject が T::VERTEX_INFO として参照する)
            static constexpr D3D11_INPUT_ELEMENT_DESC VERTEX_INFO[]
            {
                {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"TANGENT",  0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
            };

            // VERTEX と VERTEX_INFO のずれを、コンパイル時に検出する
            static_assert(offsetof(VERTEX, normal)  == 12, "VERTEX_INFO の NORMAL のオフセットと合いません");
            static_assert(offsetof(VERTEX, uv)      == 24, "VERTEX_INFO の TEXCOORD のオフセットと合いません");
            static_assert(offsetof(VERTEX, tangent) == 32, "VERTEX_INFO の TANGENT のオフセットと合いません");
        };
    }
}
