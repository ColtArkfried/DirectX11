#include "CharacterController.h"
#include "PrimitiveModel.h"
#include "SkinnedModel.h"
#include "TextureModel.h"
#include "../Device/Input.h"

using namespace Ark::Scene;
using Ark::Device::Input;

bool CharacterController::setup(bool city, const WString& shaderPath, bool useFallback)
{
    mCity = city;
    mCamera = ObjectManager::getMainCamera();
    bool autoSpawned = false;
    Model* first = nullptr;
    Model* legacy = nullptr;
    for(auto* model : ObjectManager::getModels())
    {
        auto* character = model->getCharacter();
        if(!character || model->getDeleteFlag()) continue;
        if(!legacy && character->control() == CharacterControl::Default) legacy = model;
        if(!first && character->isControlled()) first = model;
        if(character->acceptsUser()) mPlayer = model;
    }

    // 旧形式の起動設定は制御方式を明示していない個体だけを操作対象にする
    if(!mPlayer && useFallback)
    {
        if(!mCamera) return false;
        if(legacy)
        {
            legacy->getCharacter()->mSettings.control = CharacterControl::User;
            mPlayer = legacy;
        }
        else
        {
            auto* skinned = ObjectManager::createObject<SkinnedModel>();
            if(!skinned->loadCharacter(shaderPath)) return false;
            skinned->setPosition(city ? mCamera->getPosition() : XMFLOAT3(0, 0, -2));
            skinned->setRotation(0, XM_PI, 0);
            skinned->attachCharacter({{}, CharacterControl::User});
            mPlayer = skinned;
            autoSpawned = true;
        }
    }
    if(!mPlayer && !first) return true;
    if(mPlayer && !mCamera)
    {
        DUMP(L"ユーザー操作には Camera が必要です");
        return false;
    }

    // 全員が同じ地形を使う。動くモデルを固定の壁として登録しない
    const auto* reference = (mPlayer ? mPlayer : first)->getCharacter();
    const float streetY = reference->feet().y - (city && autoSpawned ? 1.62f : 0.0f);
    for(auto* model : ObjectManager::getModels())
    {
        if(model->isCharacter() || model->getDeleteFlag() || !model->getProcessFlag()) continue;
        if(city)
        {
            if(auto* street = dynamic_cast<TextureModel*>(model)) mStreets.add(*street, streetY);
        }
        else if(auto* part = dynamic_cast<PrimitiveModel*>(model))
        {
            if(part->isCube() || part->isFloor()) mStreets.add(*part, streetY);
        }
    }
    for(auto* model : ObjectManager::getModels())
    {
        if(!model->isControlled() || model->getDeleteFlag()) continue;
        if(!model->getCharacter()->setup(city ? &mStreets : nullptr))
        {
            DUMP(L"街の開始地点に立てません: %ls", model->getCharacter()->id().c_str());
            return false;
        }
    }
    if(mPlayer)
    {
        const auto* player = mPlayer->getCharacter();
        mYaw = mMoveYaw = player->facing();
        mCamera->setTarget(mPlayer, player->focusHeight() - player->mOriginHeight);
    }
    mEyeDistance = mDistance;
    mLastUpdate = std::chrono::steady_clock::now();
    return true;
}

bool CharacterController::submit(const WString& id, const CharacterCommand& command)
{
    if(id.empty()) return false;
    for(auto* model : ObjectManager::getModels())
    {
        const auto character = model->getCharacter();
        if(character && character->id() == id && model->getProcessFlag() && !model->getDeleteFlag())
        {
            return character->submit(command);
        }
    }
    return false;
}

CharacterCommand CharacterController::readInput()
{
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
    // 自動回避中も押し続けている方向へ進み、入力変更時に視点と揃える
    if(x != mInputX || z != mInputZ)
    {
        mMoveYaw = mYaw;
        mInputX = x;
        mInputZ = z;
    }
    const float sine = std::sin(mMoveYaw);
    const float cosine = std::cos(mMoveYaw);
    return {x * cosine + z * sine, z * cosine - x * sine,
        Input::isKeyDown(VK_SHIFT), Input::isKeyTrigger(VK_SPACE)};
}

void CharacterController::update()
{
    const auto now = std::chrono::steady_clock::now();
    const float dt = (std::min)(0.05f, std::chrono::duration<float>(now - mLastUpdate).count());
    mLastUpdate = now;
    if(mPlayer && mPlayer->getDeleteFlag())
    {
        mCamera->setTarget(nullptr);
        mPlayer = nullptr;
    }

    for(auto* model : ObjectManager::getModels())
    {
        if(!model->isControlled() || !model->getProcessFlag() || model->getDeleteFlag()) continue;
        const auto input = model == mPlayer ? readInput() : CharacterCommand{};
        model->getCharacter()->update(dt, input, mCity ? &mStreets : nullptr);
    }
    if(mPlayer && mPlayer->getProcessFlag()) updateCamera(dt, *mPlayer->getCharacter());
}

void CharacterController::updateCamera(float dt, const Character& player)
{
    static constexpr CameraAvoidanceSettings CAMERA_SETTINGS{};
    const bool manualCamera = Input::isMouseDown(Device::MouseButton::eRight);
    const auto position = player.feet();
    // 右肩の少し前から体の正面へ照射し、カメラの旋回から独立させる
    if(mCity)
    {
        const float forwardX = std::sin(player.facing());
        const float forwardZ = std::cos(player.facing());
        mCamera->setFlashlightPose({position.x + forwardX * 0.38f + forwardZ * 0.22f, position.y + 1.45f,
            position.z + forwardZ * 0.38f - forwardX * 0.22f}, {forwardX, -0.22f, forwardZ});
    }

    // 段差で視線が跳ねないよう、視点と注視点に同じ臨界減衰を適用する
    const float targetY = position.y + player.focusHeight();
    if(!mEyePlaced) mFocusY = targetY;
    constexpr float RESPONSE = 16.0f;
    const float decay = std::exp(-RESPONSE * dt);
    const float error = mFocusY - targetY;
    const float change = (mFocusSpeed + RESPONSE * error) * dt;
    mFocusY = targetY + (error + change) * decay;
    mFocusSpeed = (mFocusSpeed - RESPONSE * change) * decay;
    mCamera->setTarget(mPlayer, mFocusY - mPlayer->getPosition().y);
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

        // 大きな旋回を直線で補間すると円の内側を横切るため、注視点からの角度と距離を別々に進める
        const float maxTravel = EYE_SPEED * dt;
        if(XMVectorGetX(XMVector3LengthSq(move)) > maxTravel * maxTravel)
        {
            const auto offset = origin - focus;
            const float radius = XMVectorGetX(XMVector3Length(offset));
            if(radius > CAMERA_SETTINGS.minimumDistance && !mRecoveringView)
            {
                const float yaw = std::atan2(-XMVectorGetX(offset), -XMVectorGetZ(offset));
                const float pitch = std::asin(std::clamp(XMVectorGetY(offset) / radius, -1.0f, 1.0f));
                const float yawDelta = XMScalarModAngle(mYaw - yaw);
                const float pitchDelta = mPitch - pitch;
                const float angle = std::hypot(yawDelta, pitchDelta);

                // 高速ドラッグでも衝突判定の区間が長くなりすぎないようにする
                const float maxAngle = (std::min)(12.0f * dt, XM_PI / 12.0f);
                const float fraction = angle > maxAngle ? maxAngle / angle : 1.0f;
                const float nextYaw = yaw + yawDelta * fraction;
                const float nextPitch = pitch + pitchDelta * fraction;
                const float nextRadius = radius + std::clamp(distance - radius, -maxTravel, maxTravel);
                const float horizontalRadius = std::cos(nextPitch) * nextRadius;
                const auto next = XMVectorSet(-std::sin(nextYaw) * horizontalRadius,
                    (std::max)(std::sin(nextPitch) * nextRadius, position.y + 0.15f - mFocusY),
                    -std::cos(nextYaw) * horizontalRadius, 0.0f);
                move = next - offset;
            }
            else
            {
                move = XMVector3ClampLength(move, 0.0f, maxTravel);
            }
        }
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
