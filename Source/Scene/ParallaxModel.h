#pragma once
#include <d3d11.h>

// 継承元
#include "Model.h"

/*-------------------------------------------------------------------
// namespace Ark::Scene;
-------------------------------------------------------------------*/
namespace Ark
{
    namespace Scene
    {
        /*-------------------------------------------------------------------
        // パララクスマッピング(Parallax Occlusion Mapping)対応モデル
        //
        // 生成: Control::ObjectManager::createObject<ParallaxModel>(L"bricks");
        //   モデル    : Data/Assets/bricks/model/bricks.fbx
        //   シェーダー: PathRegister に "bricks_hlsl" として ParallaxMapping.hlsl を登録する
        //
        // アセットの規約
        //   ・法線マップ(slot 2)のアルファチャンネルを「高さ」として使う(1 = 高い / 0 = 低い)
        //   ・法線マップが無い場合は、視差なしの平らな面として描画される
        //   ・スペキュラマップ(slot 3)の R チャンネルが鏡面反射の強さ(無くてもよい)
        -------------------------------------------------------------------*/
        class ParallaxModel : public Model
        {
        public:

            ParallaxModel(void);
            virtual ~ParallaxModel(void) override;

            virtual void setup(void) override;    // 視差パラメータ用の定数バッファを作る
            virtual void draw(const RenderContext& rc) override;
            virtual void cleanup(void) override;

            // 視差の深さ(UV空間。0.02〜0.08 程度。大きいほど深く見えるが、歪みも増える)
            void  setHeightScale(float scale);
            float getHeightScale(void) const { return mParams.heightScale; }

            // レイマーチングの分割数(正面から見る時 min / 斜めから見る時 max)。1〜64
            void setLayerRange(float minLayers, float maxLayers);

            // 頂点フォーマット(Control::ObjectManager::createObject が T::VERTEX として参照する)
            // tangent という名前のメンバーがあれば、Control::ObjectManager が接線を詰める
            struct VERTEX
            {
                XMFLOAT3 position; // 位置座標
                XMFLOAT3 normal;   // 法線
                XMFLOAT2 uv;       // テクスチャ座標
                XMFLOAT3 tangent;  // 接線
            };

            // シェーダに送る頂点情報(Control::ObjectManager::createObject が T::VERTEX_INFO として参照する)
            static constexpr D3D11_INPUT_ELEMENT_DESC VERTEX_INFO[]
            {
                {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,  D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"NORMAL",   0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT,    0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
                {"TANGENT",  0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
            };

        private:

            // シェーダーの CB_Parallax(b1)と同じ並び。16バイトの倍数にすること
            struct PARAMS
            {
                float heightScale;
                float minLayers;
                float maxLayers;
                float pad;
            };

            PARAMS mParams      = {0.04f, 8.0f, 32.0f, 0.0f};
            bool   mParamsDirty = true; // 値が変わった時だけ GPU へ転送する

            ComPtr<ID3D11Buffer> mParamBuffer;
        };
    }
}
