#include "../Common.h"
#include "../Utility.h"
#include "../Device.h"
#include "../Scene.h"

// -------------------------------------------------------------------
// コンストラクタ
// -------------------------------------------------------------------
Camera::Camera(void) 
    : mTargetObject(nullptr)
    , mLookAt(0.0f, 0.0f, 0.0f)
    , mUp(0.0f, 1.0f, 0.0f)
    , mMove(0.0f, 0.0f, 0.0f)
    , mFovAngleY(XM_PIDIV4)
    , mAspectRatio(16.0f / 9.0f)
    , mNearZ(0.1f)
    , mFarZ(1000.0f)
{
    mViewMatrix       = XMMatrixIdentity();
    mProjectionMatrix = XMMatrixIdentity();

    // カメラとして設定
    setType(ObjectType::eCamera);
}

// -------------------------------------------------------------------
// デストラクタ
// -------------------------------------------------------------------
Camera::~Camera(void)
{
}

// -------------------------------------------------------------------
// カメラの初期設定
// -------------------------------------------------------------------
void Camera::setup(void)
{
    mTargetObject = nullptr;
    mPosition     = XMFLOAT3(0.0f, 2.0f, -10.0f);
    mLookAt       = XMFLOAT3(0.0f, 1.0f, 0.0f);
    mUp           = XMFLOAT3(0.0f, 1.0f, 0.0f);

    mMove = XMFLOAT3(0.0f, 0.0f, 0.0f);

    mIsDirty = true;

    // パラメータ設定とプロジェクション行列の初期計算
    setPerspectiveFovLH(XM_PIDIV4, 16.0f / 9.0f, 0.1f, 1000.0f);

    // ビュー行列の初期計算
    updateViewMatrix();
}

// -------------------------------------------------------------------
// カメラの前方向を取得
// -------------------------------------------------------------------
XMFLOAT3 Camera::getForward(void) const
{
    XMFLOAT3 forward;
    XMStoreFloat3(&forward, XMVector3Normalize(XMLoadFloat3(&mLookAt) - XMLoadFloat3(&mPosition)));
    return forward;
}

// -------------------------------------------------------------------
// 画面中央からの距離を短辺に対する割合で返す
// -------------------------------------------------------------------
float Camera::screenDistance(const XMFLOAT4& clip) const
{
    if(clip.w <= 0.0f || clip.z < 0.0f || clip.z > clip.w) return FLT_MAX;

    const float width  = (std::max)(mAspectRatio, 1.0f);
    const float height = (std::max)(1.0f / mAspectRatio, 1.0f);
    return std::hypot(clip.x * width, clip.y * height) / (2.0f * clip.w);
}

// -------------------------------------------------------------------
// 描画前の照準判定にも追従先の移動を反映
// -------------------------------------------------------------------
void Camera::refreshTrackingView()
{
    if(!mTargetObject) return;

    const auto target = XMLoadFloat3(&mTargetObject->getPosition()) + XMLoadFloat3(&mTargetOffset);
    if(!mIsDirty && XMVector3Equal(target, XMLoadFloat3(&mLookAt))) return;

    XMStoreFloat3(&mLookAt, target);
    updateViewMatrix();
    mIsDirty = false;
}

// -------------------------------------------------------------------
// カメラの更新
// -------------------------------------------------------------------
void Camera::update(void)
{
    // 飛行中のFキーは武器切り替えに使用
    const auto* model = dynamic_cast<const Model*>(mTargetObject);
    const bool flight = model && model->getCharacter() && model->getCharacter()->isFlightTarget();
    if(!flight && mSettings.flashlightRange > 0.0f && Input::isKeyTrigger('F'))
    {
        mFlashlightOn = !mFlashlightOn;
    }

    // ターゲットの有無で挙動を切り替える
    if(mTargetObject)
    {
        refreshTrackingView();
        return;
    }

    updateFreeCamera();

    // 毎フレーム変わるのは位置や注視点なのでビュー行列のみ更新
    if(mIsDirty)
    {
        updateViewMatrix();
        mIsDirty = false;
    }
}

// -------------------------------------------------------------------
// カメラの終了処理
// -------------------------------------------------------------------
void Camera::cleanup(void)
{
    mTargetObject = nullptr;
}

// -------------------------------------------------------------------
// 透視投影の設定
// -------------------------------------------------------------------
void Camera::setPerspectiveFovLH(float fovAngleY, float aspectRatio, float nearZ, float farZ)
{
    mFovAngleY   = fovAngleY;
    mAspectRatio = aspectRatio;
    mNearZ       = nearZ;
    mFarZ        = farZ;

    // 設定変更時のみプロジェクション行列を再計算
    updateProjectionMatrix();
}

// -------------------------------------------------------------------
// プロジェクション行列の更新
// -------------------------------------------------------------------
void Camera::updateProjectionMatrix(void)
{
    mProjectionMatrix = XMMatrixPerspectiveFovLH(mFovAngleY, mAspectRatio, mNearZ, mFarZ);
}

// -------------------------------------------------------------------
// ビュー行列の更新
// -------------------------------------------------------------------
void Camera::updateViewMatrix(void)
{
    XMVECTOR pos    = XMLoadFloat3(&mPosition);
    XMVECTOR lookAt = XMLoadFloat3(&mLookAt);
    XMVECTOR up     = XMLoadFloat3(&mUp);

    mViewMatrix = XMMatrixLookAtLH(pos, lookAt, up);
}

// -------------------------------------------------------------------
// 自由移動カメラの処理
// -------------------------------------------------------------------
void Camera::updateFreeCamera(void)
{
    // -------------------------------------------------------------
    // 右クリックドラッグによる視点回転（フリールック）
    // -------------------------------------------------------------
    if(Input::isMouseDown(Device::MouseButton::eRight))
    {
        XMFLOAT2 delta = Input::getMouseDelta();

        if(delta.x != 0.0f || delta.y != 0.0f)
        {
            float rotateSpeed = 0.003f; // 感度

            XMVECTOR pos  = XMLoadFloat3(&mPosition);
            XMVECTOR look = XMLoadFloat3(&mLookAt);
            XMVECTOR dir  = XMVectorSubtract(look, pos); // 視線ベクトル

            // Y軸（左右）回転
            float yaw     = delta.x * rotateSpeed;
            XMMATRIX rotY = XMMatrixRotationY(yaw);
            dir = XMVector3TransformNormal(dir, rotY);

            // ローカルX軸（上下）回転
            float pitch    = delta.y * rotateSpeed;
            XMVECTOR up    = XMLoadFloat3(&mUp);
            XMVECTOR right = XMVector3Normalize(XMVector3Cross(up, dir));
            XMMATRIX rotX  = XMMatrixRotationAxis(right, pitch);

            // 真上・真下で視線と上方向が平行になるのを防ぐ
            XMVECTOR pitched = XMVector3TransformNormal(dir, rotX);

            if(!mSettings.walkSpeed || std::abs(XMVectorGetY(XMVector3Normalize(pitched))) < 0.995f)
            {
                dir = pitched;
            }

            // 新しい注視点を設定
            XMFLOAT3 newLookAt;
            XMStoreFloat3(&newLookAt, XMVectorAdd(pos, dir));
            setLookAt(newLookAt);
        }
    }

    // -------------------------------------------------------------
    // 向いている方向に応じた WASD 移動
    // -------------------------------------------------------------
    // 現在の「前方向（Forward）」ベクトルを求める (mLookAt - mPosition)
    XMVECTOR posVector  = XMLoadFloat3(&mPosition);
    XMVECTOR lookVector = XMLoadFloat3(&mLookAt);
    XMVECTOR forward    = XMVector3Normalize(XMVectorSubtract(lookVector, posVector));

    float step = mMoveSpeed;
    if(mSettings.walkSpeed > 0.0f)
    {
        // 歩行時は視線を上下に動かしても高さを一定にする
        forward = XMVector3Normalize(XMVectorSetY(forward, 0.0f));
        const auto now      = std::chrono::steady_clock::now();
        const float elapsed = std::chrono::duration<float>(now - mLastMoveTime).count();
        mLastMoveTime = now;
        step          = mSettings.walkSpeed * (std::min)(elapsed, 0.1f);
    }

    // 現在の「右方向（Right）」ベクトルを求める (Up × Forward)
    XMVECTOR upVector = XMLoadFloat3(&mUp);
    XMVECTOR right    = XMVector3Normalize(XMVector3Cross(upVector, forward));

    // 移動ベクトル（キー入力を蓄積）
    XMVECTOR moveDir = XMVectorZero();

    if(Input::isKeyDown('W')) moveDir = XMVectorAdd(moveDir,      forward); // 前進
    if(Input::isKeyDown('S')) moveDir = XMVectorSubtract(moveDir, forward); // 後退
    if(Input::isKeyDown('D')) moveDir = XMVectorAdd(moveDir,      right);   // 右移動
    if(Input::isKeyDown('A')) moveDir = XMVectorSubtract(moveDir, right);   // 左移動

    // 斜め移動したときに移動速度が速くならないよう正規化
    if(XMVector3LengthSq(moveDir).m128_f32[0] > 0.0001f)
    {
        moveDir = XMVector3Normalize(moveDir);

        // 速度を掛けて mMove に加算
        XMVECTOR moveVelocity = XMVectorScale(moveDir, step);

        XMFLOAT3 moveDelta;
        XMStoreFloat3(&moveDelta, moveVelocity);

        // カメラ位置と注視点の両方を平行移動させる
        addPosition(moveDelta);
        addLookAt(moveDelta);
    }
}
