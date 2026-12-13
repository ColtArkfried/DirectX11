#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>

// 継承元
#include "BaseObject.h"
#include "EffectSystem.h"

// リソースの型(MeshListPtr / ShaderPtr など)
#include "ObjectManager.h"

// -------------------------------------------------------------------
// namespace Ark::Scene;
// -------------------------------------------------------------------
namespace Ark
{
    namespace Scene
    {
        // -------------------------------------------------------------------
        // 3Dモデルの基底クラス
        //
        // メッシュとシェーダーは ObjectManager::createModel<T>() が先に用意して
        // attach() で渡してくる。派生クラスは「頂点の型(VERTEX)」と
        // 「入力レイアウト(VERTEX_INFO)」を宣言し、draw() から drawMeshes() を
        // 呼ぶだけでよい。
        // -------------------------------------------------------------------
        class Model : public BaseObject
        {
        public:

            Model(void);
            virtual ~Model(void) override;

            virtual void setup(void) override;   // 定数バッファの作成
            virtual void update(void) override;
            virtual void draw(const RenderContext& rc) = 0;
            virtual void cleanup(void) override; // リソースの参照を手放す

            // ObjectManager::createModel から呼ばれる(外部から呼ぶ必要はない)
            void attach(MeshListPtr meshes, ShaderPtr shader) { mMeshes = std::move(meshes); mShader = std::move(shader); }

            const XMFLOAT3& getRotation(void) const { return mRotation; }
            void setRotation(const XMFLOAT3& rot) { mRotation = rot; mIsDirty = true; }
            void setRotation(float vx, float vy, float vz) { mRotation.x = vx; mRotation.y = vy; mRotation.z = vz; mIsDirty = true; }

            const XMFLOAT3& getScale(void) const { return mScale; }
            void setScale(const XMFLOAT3& scale) { mScale = scale; mIsDirty = true; }
            void setScale(float vx, float vy, float vz) { mScale.x = vx; mScale.y = vy; mScale.z = vz; mIsDirty = true; }

            const XMMATRIX& getWorldMatrix() const { return mWorldMatrix; }

            void setEffects(const EffectSettings& settings) { mEffects = settings; }
            const EffectSettings& getEffects() const { return mEffects; }

            void drawDepth(const RenderContext& rc) { drawMeshes(rc, true); }

        protected:

            void updateWorldMatrix(void);

            // シェーダーと定数バッファをセットし、全メッシュを描画する
            void drawMeshes(const RenderContext& rc, bool depthOnly = false);

            EffectSettings mEffects;
            XMFLOAT3 mRotation = {0.0f, 0.0f, 0.0f};
            XMFLOAT3 mScale = {1.0f, 1.0f, 1.0f};

            // キャッシュ用ワールド行列
            XMMATRIX mWorldMatrix = XMMatrixIdentity();

            // 共有リソース(ObjectManager のキャッシュと共有。解放は ObjectManager が行う)
            MeshListPtr mMeshes;
            ShaderPtr   mShader;

            // オブジェクトごとの定数バッファ(カメラのWVP行列をシェーダーへ送る)
            ComPtr<ID3D11Buffer> mConstantBuffer;
        };
    }
}
