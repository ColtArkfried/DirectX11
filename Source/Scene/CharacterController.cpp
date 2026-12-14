#include "CharacterController.h"
#include "PrimitiveModel.h"
#include "TextureModel.h"
#include "../Device/Input.h"

using namespace Ark::Scene;
using Ark::Device::Input;

bool CharacterController::setup(bool city)
{
    mCamera = ObjectManager::getMainCamera();
    if(!mCamera) return false;
    mPlayer = ObjectManager::createObject<SkinnedModel>();
    if(!mPlayer->loadCharacter())
    {
        DUMP(L"キャラクターのモデル、テクスチャ、モーションの読み込みに失敗しました");
        return false;
    }
    mCity = city;
    if(mCity)
    {
        // FogCityの自由視点の足元を出発地点にする
        mSpawn = mCamera->getPosition();
        for(auto* model : ObjectManager::getModels())
        {
            if(auto* street = dynamic_cast<TextureModel*>(model)) mStreets.add(*street, mSpawn.y - 1.62f);
        }
        mSpawn.y = mStreets.groundAt(mSpawn, 0.0f);
        if(mSpawn.y < -10 || mStreets.blocked(mSpawn))
        {
            DUMP(L"街の開始地点に立てません");
            return false;
        }
    }
    else
    {
        // テストコースの固定形状も街と同じ三角形でカメラの衝突を判定する
        for(auto* model : ObjectManager::getModels())
        {
            auto* part = dynamic_cast<PrimitiveModel*>(model);
            if(!part || !part->getProcessFlag() || part->getDeleteFlag()) continue;
            if(part->isCube() || part->isFloor()) mStreets.add(*part, mSpawn.y);
        }
    }
    mInputX = mInputZ = 0;
    mBlockedTime = mRearTurnTime = 0.0f;
    mEyePlaced = false;
    mFocusSpeed = mExtendDelay = 0.0f;
    mReturningEye = false;
    mRecoveringView = false;
    mEyeStuckTime = 0.0f;
    mEyeDistance = mDistance;
    mPlayer->setPosition(mSpawn);
    mCamera->setTarget(mPlayer, 1.0f);
    mLastUpdate = std::chrono::steady_clock::now();
    return true;
}

void CharacterController::update()
{
    static constexpr CameraAvoidanceSettings CAMERA_SETTINGS{};
    using Motion = SkinnedModel::Motion;
    const auto now = std::chrono::steady_clock::now();
    const float dt = (std::min)(0.05f, std::chrono::duration<float>(now - mLastUpdate).count());
    mLastUpdate = now;

    // 視界を戻す短い旋回中だけマウスによる上書きを止める
    if(mRearTurnTime <= 0.0f && Input::isMouseDown(Device::MouseButton::eRight))
    {
        const auto delta = Input::getMouseDelta();
        mYaw = XMScalarModAngle(mYaw + delta.x * 0.005f);
        mMoveYaw = XMScalarModAngle(mMoveYaw + delta.x * 0.005f);
        mPitch = std::clamp(mPitch + delta.y * 0.005f, -0.15f, 1.1f);
    }
    mDistance = std::clamp(mDistance - Input::getMouseWheelDelta() * 0.4f, 2.3f, 8.0f);

    // カメラの水平角を基準に入力方向を決め、斜め移動でも速度を一定にする
    const int x = Input::isKeyDown('D') - Input::isKeyDown('A');
    const int z = Input::isKeyDown('W') - Input::isKeyDown('S');
    const bool manualCamera = Input::isMouseDown(Device::MouseButton::eRight);
    // 自動回避中も押し続けている方向へ進み、入力変更時に視点と揃える
    if(x != mInputX || z != mInputZ)
    {
        mMoveYaw = mYaw;
        mInputX = x;
        mInputZ = z;
    }
    const bool moving = x || z;
    const bool run = Input::isKeyDown(VK_SHIFT);
    auto position = mPlayer->getPosition();
    if(moving)
    {
        const float heading = mMoveYaw + std::atan2(static_cast<float>(x), static_cast<float>(z));
        const float turn = XMScalarModAngle(heading - mFacing);
        mFacing = XMScalarModAngle(mFacing + std::clamp(turn, -dt * 12.0f, dt * 12.0f));
        const float travel = (run ? 4.6f : 1.65f) * dt;
        position.x += std::sin(heading) * travel;
        position.z += std::cos(heading) * travel;
        if(mCity) position = mStreets.slide(mPlayer->getPosition(), position);
    }

    if(mAirTime == 0.0f && Input::isKeyTrigger(VK_SPACE))
    {
        mVelocity = 5.3f;
        mLanding = 0.0f;
    }
    const float oldY = position.y;
    position.y += (mVelocity - 6.0f * dt) * dt;
    mVelocity -= 12.0f * dt;

    // 接地中だけ足元から一段分の高さまで上面に乗れるようにする
    const float stepHeight = moving && mAirTime == 0.0f && mVelocity <= 0.0f ? StreetCollision::STEP_HEIGHT : 0.0f;

    // 水平な床と直方体の上面に着地し、側面では水平移動だけを押し戻す
    constexpr float RADIUS = 0.36f;
    float ground = mCity ? mStreets.groundAt({position.x, oldY, position.z}, mAirTime > 0 ? 0.01f : StreetCollision::STEP_HEIGHT) : -1000.0f;
    for(const auto* model : ObjectManager::getModels())
    {
        const auto* part = dynamic_cast<const PrimitiveModel*>(model);
        if(!part || !part->getProcessFlag() || part->getDeleteFlag()) continue;
        const auto& center = part->getPosition();
        const auto& scale = part->getScale();
        const float halfX = std::abs(scale.x) * 0.5f;
        const float halfZ = std::abs(scale.z) * 0.5f;
        const float dx = position.x - center.x;
        const float dz = position.z - center.z;
        if(part->isFloor())
        {
            if(std::abs(dx) <= halfX && std::abs(dz) <= halfZ)
                ground = (std::max)(ground, center.y);
            continue;
        }
        if(!part->isCube()) continue;
        const float top = center.y + std::abs(scale.y) * 0.5f;
        const float bottom = 2.0f * center.y - top;
        const float px = halfX + RADIUS - std::abs(dx);
        const float pz = halfZ + RADIUS - std::abs(dz);
        if(px <= 0 || pz <= 0) continue;
        if(oldY + stepHeight >= top - 0.001f) ground = (std::max)(ground, top);
        else if(position.y + 1.75f > bottom)
        {
            if(px < pz) position.x += std::copysign(px, dx);
            else position.z += std::copysign(pz, dz);
        }
    }

    if(position.y < -10.0f)
    {
        position = mSpawn;
        ground = mSpawn.y;
    }
    const auto& old = mPlayer->getPosition();
    const bool advancing = moving && (std::abs(old.x - position.x) + std::abs(old.z - position.z) > 0.0001f);
    Motion motion = advancing ? (run ? Motion::Run : Motion::Walk) : Motion::Idle;
    if(position.y <= ground && mVelocity <= 0.0f)
    {
        position.y = ground;
        if(mAirTime > 0.1f) mLanding = 0.25f;
        mVelocity = mAirTime = 0.0f;
        if(mLanding > 0.0f)
        {
            mLanding -= dt;
            if(advancing) motion = run ? Motion::RunLand : Motion::WalkLand;
        }
    }
    else
    {
        mAirTime += dt;
        motion = mAirTime < 0.26f ? Motion::Jump : Motion::Air;
    }
    mPlayer->setPosition(position);
    mPlayer->setRotation(0, mFacing + XM_PI, 0);
    mPlayer->animate(motion, dt);

    // 右肩の少し前から体の正面へ照射し、カメラの旋回から独立させる
    if(mCity)
    {
        const float forwardX = std::sin(mFacing);
        const float forwardZ = std::cos(mFacing);
        mCamera->setFlashlightPose({position.x + forwardX * 0.38f + forwardZ * 0.22f, position.y + 1.45f,
            position.z + forwardZ * 0.38f - forwardX * 0.22f}, {forwardX, -0.22f, forwardZ});
    }

    // 段差で視線が跳ねないよう、視点と注視点に同じ臨界減衰を適用する
    const float targetY = position.y + 1.0f;
    if(!mEyePlaced) mFocusY = targetY;
    constexpr float RESPONSE = 16.0f;
    const float decay = std::exp(-RESPONSE * dt);
    const float error = mFocusY - targetY;
    const float change = (mFocusSpeed + RESPONSE * error) * dt;
    mFocusY = targetY + (error + change) * decay;
    mFocusSpeed = (mFocusSpeed - RESPONSE * change) * decay;
    mCamera->setTarget(mPlayer, mFocusY - position.y);
    const XMVECTOR focus = XMVectorSet(position.x, mFocusY, position.z, 0);
    const float horizontal = std::cos(mPitch);
    const auto direction = [&](float yaw)
    {
        return XMVectorSet(-std::sin(yaw) * horizontal, std::sin(mPitch), -std::cos(yaw) * horizontal, 0);
    };
    const auto available = [&](FXMVECTOR back)
    {
        return mStreets.cameraDistance(focus, back, mDistance);
    };
    constexpr float STEP = XM_PI / 60.0f;
    // 開始時の背面方向へ最短の弧を描き、旋回の両端で減速する
    const bool turning = mRearTurnTime > 0.0f;
    if(turning)
    {
        constexpr float TURN_DURATION = 0.2f;
        const float t = (std::min)(mRearTurnTime / TURN_DURATION, 1.0f);
        mYaw = XMScalarModAngle(mRearTurnStart + mRearTurnArc * t * t * (3.0f - 2.0f * t));
        mRearTurnTime = t >= 1.0f ? 0.0f : mRearTurnTime + dt;
    }

    const auto back = direction(mYaw);
    float limit = available(back);
    bool retract = false;
    if(limit < mDistance - 0.001f)
    {
        // 投影行列の横倍率から水平画角の半分を求め、左右の画面端まで調べる
        const float halfFovX = std::atan2(1.0f, XMVectorGetX(mCamera->getProjectionMatrix().r[0]));
        const int steps = static_cast<int>(std::ceil(halfFovX / STEP));
        bool keepYaw = false;
        for(int i = 1; i <= steps; ++i)
        {
            const float offset = (std::min)(i * STEP, halfFovX);
            if(available(direction(mYaw - offset)) >= mDistance - 0.001f ||
                available(direction(mYaw + offset)) >= mDistance - 0.001f)
            {
                keepYaw = true;
                break;
            }
        }

        retract = mStreets.cameraOccluded(focus, back, mDistance);
        if(keepYaw && !retract)
        {
            // 両側を見通せる細い柱だけを距離判定から外し、背後の壁までの距離は守る
            const auto side = XMVectorSet(std::cos(mYaw), 0, -std::sin(mYaw), 0) * 0.24f;
            const float left = mStreets.cameraDistance(focus - side, back, mDistance);
            const float right = mStreets.cameraDistance(focus + side, back, mDistance);
            const float open = (std::min)(left, right);
            if(mEyePlaced) limit = (std::max)(limit, open);
        }
    }

    // 旋回中は入力先と実際のカメラ位置の両方から遮蔽を調べる
    bool hidden = false;
    if(mEyePlaced)
    {
        const auto ray = XMLoadFloat3(&mCamera->getPosition()) - focus;
        const float length = XMVectorGetX(XMVector3Length(ray));
        if(length > 0.2f && mStreets.cameraOccluded(focus, ray / length, length))
        {
            hidden = true;
            retract = true;
            limit = (std::min)(limit, mStreets.cameraDistance(focus, ray / length, length));
        }
    }
    // 入力が続いていても、実際の視点で遮蔽や過度な接近が続いたら視界を戻す
    if(mEyePlaced && !turning)
    {
        const auto desiredEye = focus + back * mDistance;
        const float coverage = mStreets.cameraCoverage(desiredEye, focus, CAMERA_SETTINGS.playerHalfWidth);
        const bool blocked = coverage >= CAMERA_SETTINGS.coverageThreshold;
        mBlockedTime = blocked ? mBlockedTime + dt : 0.0f;
        if(mTurnHold > 0.0f) mTurnHold = (std::max)(0.0f, mTurnHold - dt);
        if(mBlockedTime >= CAMERA_SETTINGS.blockedDuration && !manualCamera && mRearTurnTime <= 0.0f &&
            (mTurnHold <= 0.0f || coverage >= CAMERA_SETTINGS.coverageThreshold))
        {
            // 小さい回転角から左右を探索し、移動先でも遮蔽率と球の接触を確認する
            float target = mYaw;
            float bestAngle = XM_PI;
            for(int i = 1; i <= 90; ++i)
            {
                for(int sign : {mTurnSign == 0 ? -1 : mTurnSign, mTurnSign == 0 ? 1 : -mTurnSign})
                {
                    const float angle = sign * i * XM_PI / 180.0f;
                    const float yaw = XMScalarModAngle(mYaw + angle);
                    const auto candidateEye = focus + direction(yaw) * mDistance;
                    const float candidateCoverage = mStreets.cameraCoverage(candidateEye, focus, CAMERA_SETTINGS.playerHalfWidth);
                    const auto path = candidateEye - XMLoadFloat3(&mCamera->getPosition());
                    float hitFraction = 1.0f;
                    if(candidateCoverage >= CAMERA_SETTINGS.coverageThreshold ||
                        mStreets.cameraBlockedIgnoring(XMLoadFloat3(&mCamera->getPosition()), path, hitFraction)) continue;
                    target = yaw;
                    bestAngle = std::abs(angle);
                    mTurnSign = sign;
                    break;
                }
                if(bestAngle < XM_PI) break;
            }
            if(bestAngle < XM_PI)
            {
                mRearTurnStart = mYaw;
                mRearTurnArc = XMScalarModAngle(target - mYaw);
                mRearTurnTime = dt;
                mTurnHold = CAMERA_SETTINGS.directionHold;
            }
            else
            {
                // 回り込める候補が無いときは希望位置まで球を飛ばして距離を詰める
                limit = mStreets.cameraDistance(focus, back, mDistance);
                retract = true;
            }
            mBlockedTime = 0.0f;
        }
    }
    // 回り込み後も壁の裏に残った場合は、通常の速度制限を保って復帰する
    if(turning && mRearTurnTime == 0.0f && hidden) mReturningEye = true;
    if(mReturningEye) limit = available(back);
    limit = (std::max)(0.2f, limit);
    // 角をかすめたときは、見通しが安定してからカメラを引く
    if(limit < mEyeDistance - 0.02f) mExtendDelay = 0.12f;
    else mExtendDelay = (std::max)(0.0f, mExtendDelay - dt);
    if(mExtendDelay > 0.0f) limit = (std::min)(limit, mEyeDistance);
    const float rate = limit < mEyeDistance ? CAMERA_SETTINGS.retractRate : CAMERA_SETTINGS.extendRate;
    float distance = mEyeDistance + (limit - mEyeDistance) * (1.0f - std::exp(-rate * dt));
    // 旋回中は半径を広げず、回り込んでから通常の距離に戻す
    if(turning) distance = (std::min)(distance, mEyeDistance);
    if(!mEyePlaced) distance = (std::min)(distance, limit);
    XMFLOAT3 eye;
    XMStoreFloat3(&eye, focus + back * distance);
    eye.y = (std::max)(eye.y, position.y + 0.15f);
    constexpr float EYE_SPEED = 10.0f;
    if(mEyePlaced)
    {
        const auto& start = mCamera->getPosition();
        const auto origin = XMLoadFloat3(&start);
        auto move = XMLoadFloat3(&eye) - origin;

        // 停止後の追いつき速度を制限し、現在位置から移動先までを判定する
        move = XMVector3ClampLength(move, 0.0f, EYE_SPEED * dt);
        XMFLOAT3 delta;
        XMStoreFloat3(&delta, move);
        XMFLOAT3 contact = {};
        // 肩だけが見えた段階で引き返さないよう、目標位置までの経路を確認する
        XMFLOAT3 path;
        XMStoreFloat3(&path, XMLoadFloat3(&eye) - origin);
        if(!mReturningEye && ((mRecoveringView && mStreets.cameraBlocked(start, path, contact)) ||
            mStreets.cameraBlocked(start, delta, contact)))
        {
            const auto normal = XMLoadFloat3(&contact);
            mRecoveringView = mRecoveringView || hidden;
            retract = retract || mRecoveringView;

            // 斜めの経路が壁に当たるときは、今の視線に沿って先に距離を縮める
            const auto radial = focus - origin;
            const float remaining = XMVectorGetX(XMVector3Length(radial)) - limit;
            if(retract && remaining > 0.001f)
            {
                const float step = (std::min)(remaining * (1.0f - std::exp(-12.0f * dt)), EYE_SPEED * dt);
                const auto inward = XMVector3Normalize(radial) * step;
                XMStoreFloat3(&delta, XMVector3Normalize(radial) * remaining);
                XMFLOAT3 obstacle;
                if(!mStreets.cameraBlocked(start, delta, obstacle))
                {
                    XMStoreFloat3(&eye, origin + inward);
                    mEyeStuckTime = 0.0f;
                    mCamera->setPosition(eye);
                    mEyeDistance = XMVectorGetX(XMVector3Length(radial)) - step;
                    return;
                }
            }

            // 壁の裏にいる場合は、見通しが戻る最寄りの縁に沿って移動する
            const auto requested = move;
            if(mRecoveringView)
            {
                const auto tangent = XMVector3Normalize(XMVector3Cross(g_XMIdentityR1, normal));
                const auto vertical = XMVector3Cross(normal, tangent);
                bool found = false;
                for(float span = 0.25f; span <= mDistance && !found; span += 0.25f)
                {
                    for(const auto& axis : {tangent, -tangent, vertical, -vertical})
                    {
                        const auto ray = origin + axis * span - focus;
                        const float length = XMVectorGetX(XMVector3Length(ray));
                        if(length < 0.2f || mStreets.cameraDistance(focus, ray / length, length) < length - 0.001f) continue;
                        XMStoreFloat3(&delta, axis * span);
                        XMFLOAT3 obstacle;
                        if(mStreets.cameraBlocked(start, delta, obstacle)) continue;
                        XMFLOAT3 corner;
                        XMStoreFloat3(&corner, origin + axis * span);
                        XMStoreFloat3(&delta, -ray * (std::max)(0.0f, 1.0f - limit / length));
                        if(mStreets.cameraBlocked(corner, delta, obstacle)) continue;
                        move = axis * (std::min)(span, 5.0f * dt);
                        found = true;
                        break;
                    }
                }
            }
            XMStoreFloat3(&delta, move);
            const auto slid = mStreets.slideCamera(start, delta);
            move = XMLoadFloat3(&slid) - origin;

            // 複数の面に挟まれて目標へ進めない場合だけ、キャラクター側から視点を取り直す
            const float progress = XMVectorGetX(XMVector3Dot(move, requested));
            const float requestedSq = XMVectorGetX(XMVector3LengthSq(requested));
            const bool stuck = XMVectorGetX(XMVector3LengthSq(XMLoadFloat3(&path))) > 0.01f
                && progress < requestedSq * 0.1f;
            mEyeStuckTime = stuck ? mEyeStuckTime + dt : 0.0f;
            if(mEyeStuckTime >= 0.25f) mReturningEye = true;
        }
        else
        {
            mRecoveringView = false;
            mEyeStuckTime = 0.0f;
        }
        if(mReturningEye)
        {
            // 隙間から抜ける途中で追従先へ引き返さないよう、安全な位置まで移動を続ける
            XMFLOAT3 center;
            XMStoreFloat3(&center, focus);
            XMStoreFloat3(&delta, XMLoadFloat3(&eye) - focus);
            const auto safe = mStreets.cameraPosition(center, delta);
            const auto offset = XMLoadFloat3(&safe) - origin;
            mReturningEye = XMVectorGetX(XMVector3Length(offset)) > EYE_SPEED * dt;
            move = XMVector3ClampLength(offset, 0.0f, EYE_SPEED * dt);
        }
        XMStoreFloat3(&eye, origin + move);
        distance = XMVectorGetX(XMVector3Length(XMLoadFloat3(&eye) - focus));
    }
    mEyePlaced = true;
    mEyeDistance = distance;
    mCamera->setPosition(eye);
}
