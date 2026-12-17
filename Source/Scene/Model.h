#pragma once
#include <d3d11.h>
#include <d3dcompiler.h>

// 継承元
#include "BaseObject.h"
#include "Character.h"
#include <memory>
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
            inline static bool enableCulling = true; // 全描画パスの視錐台カリング
            virtual ~Model(void) override;

            virtual void setup(void) override;   // 定数バッファの作成
            virtual void update(void) override;
            virtual void draw(const RenderContext& rc) = 0;
            virtual void cleanup(void) override; // リソースの参照を手放す

            const MeshListPtr& getMeshes() const { return mMeshes; }

            // ObjectManager::createModel から呼ばれる(外部から呼ぶ必要はない)
            void attach(MeshListPtr meshes, ShaderPtr shader) { mMeshes = std::move(meshes); mShader = std::move(shader); }

            const XMFLOAT3& getRotation(void) const { return mRotation; }
            void setRotation(const XMFLOAT3& rot);
            void setRotation(float vx, float vy, float vz) { setRotation({vx, vy, vz}); }

            const XMFLOAT3& getScale(void) const { return mScale; }
            void setScale(const XMFLOAT3& scale) { mScale = scale; mIsDirty = true; }
            void setScale(float vx, float vy, float vz) { mScale.x = vx; mScale.y = vy; mScale.z = vz; mIsDirty = true; }

            const XMMATRIX& getWorldMatrix() const { return mWorldMatrix; }

            // -------------------------------------------------------------------
            // 材質の設定
            // -------------------------------------------------------------------
            void setMaterial(XMFLOAT4 color, float roughness, float metallic)
            {
                mBaseColor = color;
                mSurface   = {roughness, metallic, 0, 0};
            }

            // -------------------------------------------------------------------
            // キャラクターの設定
            // -------------------------------------------------------------------
            void attachCharacter(const CharacterSettings& settings)
            {
                mCharacter = std::make_unique<Character>(*this, settings);
            }
            Character* getCharacter() const { return mCharacter.get(); }
            bool isCharacter() const { return mCharacter != nullptr; }
            bool isControlled() const { return mCharacter && mCharacter->isControlled(); }

            void setCameraIgnore(bool ignored) { mCameraIgnore = ignored; }
            bool isCameraIgnored() const { return mCameraIgnore; }

            void setEffects(const EffectSettings& settings) { mEffects = settings; }
            const EffectSettings& getEffects() const { return mEffects; }

            void drawDepth(const RenderContext& rc) { drawMeshes(rc, true); }

        protected:

            void updateWorldMatrix(void);

            // シェーダーと定数バッファをセットし、全メッシュを描画する
            void drawMeshes(const RenderContext& rc, bool depthOnly = false);

            XMFLOAT4 mBaseColor = {1, 1, 1, 0};     // RGBとプリミティブの単色表示フラグ
            XMFLOAT4 mSurface   = {0.65f, 0, 0, 0}; // 粗さと金属度

            bool mCameraIgnore = false; // カメラの遮蔽判定から除外する
            EffectSettings mEffects;

            bool mHasRotation         = false;              // 無回転時は座標変換を省略
            XMMATRIX mRotationMatrix  = XMMatrixIdentity(); // ローカルからワールドへの回転
            XMMATRIX mInverseRotation = XMMatrixIdentity(); // 拡縮を含まない逆回転
            XMFLOAT3 mScale           = {1.0f, 1.0f, 1.0f};

            // キャッシュ用ワールド行列
            XMMATRIX mWorldMatrix = XMMatrixIdentity();

            // 共有リソース(ObjectManager のキャッシュと共有。解放は ObjectManager が行う)
            MeshListPtr mMeshes;
            ShaderPtr   mShader;

            // オブジェクトごとの定数バッファ(カメラのWVP行列をシェーダーへ送る)
            ComPtr<ID3D11Buffer> mConstantBuffer;
            ComPtr<ID3D11Buffer> mBoneBuffer; // スキニング用の行列（静的モデルは未使用）

        private:
            std::unique_ptr<Character> mCharacter; // キャラクターとして配置したモデルだけが所有する

            XMFLOAT3 mRotation = {}; // 行列と同時に更新する回転角（ラジアン）
        };
    }
}
