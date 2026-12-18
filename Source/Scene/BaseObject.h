#pragma once

#include "../Common.h"
#include <d3d11.h>

// -------------------------------------------------------------------
// namespace Ark::Scene;
// -------------------------------------------------------------------
namespace Ark
{
    namespace Scene
    {
        // -------------------------------------------------------------------
        // オブジェクトカテゴリ
        // mType（BaseObject::setType）に設定する種別として使用する。
        // -------------------------------------------------------------------
        enum class ObjectType : unsigned int
        {
            eNullObject = 0, // 未使用
            eLight,          // ライト
            eCamera,         // カメラ
            eSkybox,         // 天球
            eCharacter,      // キャラクター
            eModel,          // 3Dモデル
        };

        // -------------------------------------------------------------------
        // 描画に必要なパラメータの構造体
        // -------------------------------------------------------------------
        struct RenderContext
        {
            ID3D11DeviceContext* pContext;
            XMMATRIX viewMatrix;
            XMMATRIX projectionMatrix;
            XMFLOAT3 skyColor          = {1, 1, 1};
            mutable uint64_t triangles = 0; // この描画パスで送出した三角形の数
        };

        // -------------------------------------------------------------------
        // ベースクラス
        // -------------------------------------------------------------------
        class BaseObject
        {
        public:

            BaseObject(void);
            virtual ~BaseObject(void);

            BaseObject(const BaseObject& copy);

            const BaseObject& operator=(const BaseObject& copy);

            virtual void setup(void)=0;
            virtual void update(void)=0;
            virtual void cleanup(void)=0;

            const ObjectType getType(void) const { return mType; }

            // 活性・非活性のフラグ
            void processDisable(void) { mProcessFlag = false; }
            void processEnable(void)  { mProcessFlag = true;  }
            const bool getProcessFlag(void) const { return mProcessFlag; }

            // 削除フラグ
            void deleteObject(void) { mDeleteFlag = true; }
            const bool getDeleteFlag(void) const { return mDeleteFlag; }

            const XMFLOAT3& getPosition(void) const { return mPosition; }
            void setPosition(const XMFLOAT3& pos) { mPosition = pos; mIsDirty = true; }
            void setPosition(float vx, float vy, float vz) { mPosition.x = vx; mPosition.y = vy; mPosition.z = vz; mIsDirty = true; }

            void addPosition(const XMFLOAT3& pos){
                mPosition.x += pos.x;
                mPosition.y += pos.y;
                mPosition.z += pos.z;
                mIsDirty = true;
            }
            void addPosition(float vx, float vy, float vz){
                mPosition.x += vx;
                mPosition.y += vy;
                mPosition.z += vz;
                mIsDirty = true; 
            }

        protected:

            // 識別の変更は外側から行えない
            void setType(ObjectType type) { mType = type; }

            ObjectType mType;        // 識別用
            bool       mProcessFlag; // マネージャーに処理を行わせるフラグ
            bool       mDeleteFlag;  // マネージャーに破棄させるフラグ

            XMFLOAT3 mPosition;
            bool mIsDirty = true; // 値に変更があった時だけ行列を計算するフラグ
        };
    }
}
