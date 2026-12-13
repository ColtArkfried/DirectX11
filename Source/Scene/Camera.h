#pragma once

// 継承元
#include "BaseObject.h"
#include <chrono>

// -------------------------------------------------------------------
// namespace Ark::Scene;
// -------------------------------------------------------------------
namespace Ark
{
    namespace Scene
    {
        // カメラごとの視界設定。距離や速度が0の機能は無効
        struct CameraSettings
        {
            XMFLOAT3 fogColor = {0.2f, 0.2f, 0.2f};
            float fogStart = 0.0f;
            float fogDensity = 0.0f;
            float flashlightRange = 0.0f;
            float flashlightIntensity = 3.0f;
            float walkSpeed = 0.0f; // 1秒あたりの水平移動距離
        };

        // -------------------------------------------------------------------
        // カメラ制御クラス
        // -------------------------------------------------------------------
        class Camera : public BaseObject
        {
        public:
            Camera(void);
            virtual ~Camera(void) override;

            virtual void setup(void) override;
            virtual void update(void) override;
            virtual void cleanup(void) override;

            void setSettings(const CameraSettings& settings) { mSettings = settings; }
            const CameraSettings& getSettings(void) const { return mSettings; }
            bool isFlashlightOn(void) const { return mFlashlightOn && mSettings.flashlightRange > 0.0f; }
            XMFLOAT3 getForward(void) const;

            // 速度
            void setMoveSpeed(float f) { mMoveSpeed = f; }
            const float getMoveSpeed(void) const { return mMoveSpeed; }

            void setMove(const XMFLOAT3& v) { mMove = v; }
            void setMove(float vx, float vy, float vz) { mMove.x = vx; mMove.y = vy; mMove.z = vz; }
            const XMFLOAT3& getMove(void) const { return mMove; }

            // 追従ターゲットの設定
            void setTarget(const BaseObject* target, float height = 0.0f)
            {
                mTargetObject = target;
                mTargetHeight = height;
            }

            // カメラの各種パラメータ設定
            void setLookAt(const XMFLOAT3& lookAt) { mLookAt = lookAt; mIsDirty = true; }
            void setLookAt(float vx, float vy, float vz) { mLookAt.x = vx; mLookAt.y = vy; mLookAt.z = vz; mIsDirty = true; }

            void addLookAt(const XMFLOAT3& lookAt) { mLookAt.x += lookAt.x; mLookAt.y += lookAt.y;  mLookAt.z += lookAt.z;  mIsDirty = true; }
            void addLookAt(float vx, float vy, float vz) { mLookAt.x += vx; mLookAt.y += vy; mLookAt.z += vz;mIsDirty = true; }

            void setUpVector(const XMFLOAT3& up) { mUp = up; mIsDirty = true; }
            void setUpVector(float vx, float vy, float vz) { mUp.x = vx; mUp.y = vy; mUp.z = vz; mIsDirty = true; }

            // 行列の取得
            XMMATRIX getViewMatrix(void) const { return mViewMatrix; };
            XMMATRIX getProjectionMatrix(void) const { return mProjectionMatrix; };

        private:

            void setPerspectiveFovLH(float fovAngleY, float aspectRatio, float nearZ, float farZ);
            void updateProjectionMatrix(void);
            void updateViewMatrix(void);

            void updateFreeCamera(void);
            void updateTrackingCamera(void);

            CameraSettings mSettings;
            bool mFlashlightOn = true;
            std::chrono::steady_clock::time_point mLastMoveTime;

            // 追従対象のオブジェクト
            const BaseObject* mTargetObject;
            float mTargetHeight = 0.0f; // 追従対象の原点から注視点までの高さ

            // カメラの姿勢情報
            XMFLOAT3 mLookAt; // 注視点
            XMFLOAT3 mUp;     // 上方向ベクトル

            float       mMoveSpeed   = 5.0f;  // 移動速度;
            float       mRotateSpeed = 0.01f; // 回転速度;
            XMFLOAT3 mMove;          // 移動量

            // 行列データ
            XMMATRIX mViewMatrix;
            XMMATRIX mProjectionMatrix;


            // プロジェクション用パラメータ
            float mFovAngleY;
            float mAspectRatio;
            float mNearZ;
            float mFarZ;


        };
    }
}
