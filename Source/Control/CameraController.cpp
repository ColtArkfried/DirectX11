#include "../Scene.h"
#include "../Control.h"
#include "../Utility.h"

CameraController::View CameraController::mView;

// -------------------------------------------------------------------
// 追従位置と回避状態を初期化
// -------------------------------------------------------------------
void CameraController::setup(const Character& player, bool city)
{
    mView = {};
    mCity = city;

    auto* camera = ObjectManager::getMainCamera();
    if(!camera) return;

    mView.yaw         = player.facing();
    mView.eyeDistance = mView.distance;
    camera->setTarget(&player.mModel, player.focusHeight() - player.mOriginHeight);

    if(player.mSettings.flight)
    {
        const auto& flight = SceneBuilder::getFlightSettings();
        if(flight.enabled) camera->setFarZ(flight.farClip);

        update(0.0f, player, false);
        camera->refreshTrackingView();
    }
}

// -------------------------------------------------------------------
// 自動旋回中は手動操作を止め、移動方向に反映する回転量を返す
// -------------------------------------------------------------------
float CameraController::rotate(float x, float y)
{
    if(mView.rearTurnTime > 0.0f) return 0.0f;

    const float turn = x * 0.005f;
    mView.yaw        = XMScalarModAngle(mView.yaw + turn);
    mView.pitch      = std::clamp(mView.pitch + y * 0.005f, -0.15f, 1.1f);
    return turn;
}

// -------------------------------------------------------------------
// ホイールで追従距離を変更
// -------------------------------------------------------------------
void CameraController::zoom(float wheel)
{
    mView.distance = std::clamp(mView.distance - wheel * 0.4f, 2.3f, 8.0f);
}

// -------------------------------------------------------------------
// 追従カメラの位置と向きの調整
// -------------------------------------------------------------------
void CameraController::update(float dt, const Character& player, bool manualCamera)
{
    auto* camera = ObjectManager::getMainCamera();
    if(!camera) return;

    static constexpr CameraAvoidanceSettings CAMERA_SETTINGS{};
    const auto position = player.feet();

    // 右肩の少し前から体の正面へ照射し、カメラの旋回から独立させる
    if(mCity)
    {
        const float forwardX = std::sin(player.facing());
        const float forwardZ = std::cos(player.facing());
        camera->setFlashlightPose({position.x + forwardX * 0.38f + forwardZ * 0.22f, position.y + 1.45f,
            position.z + forwardZ * 0.38f - forwardX * 0.22f}, {forwardX, -0.22f, forwardZ});
    }

    if(player.mSettings.flight)
    {
        // 宙返り中もカメラの上方向と注視点を同じ姿勢で回す
        const auto axes   = XMMatrixRotationQuaternion(XMLoadFloat4(&player.mFlightOrientation));
        const auto offset = XMVectorSet(0, player.focusHeight() - player.mOriginHeight, 0, 0) + axes.r[1] * 0.38f;

        XMFLOAT3 targetOffset, up, eye;
        XMStoreFloat3(&up, axes.r[1]);

        // ブースト時はカメラと注視点を同じ量だけ揺らし、照準の向きを保つ
        const auto& flight = SceneBuilder::getFlightSettings();
        float distance     = mView.distance;
        auto target        = offset;
        if(flight.enabled)
        {
            const float boost = player.boostRatio(flight);
            mView.shakePhase  = XMScalarModAngle(mView.shakePhase + dt * 65.0f);
            target += (axes.r[0] * std::sin(mView.shakePhase) + axes.r[1] * std::cos(mView.shakePhase * 2)) * (0.004f * boost);
            camera->setFlightFov(XMConvertToRadians(45.0f + 15.0f * boost));
            distance += 0.65f * boost;
        }

        XMStoreFloat3(&targetOffset, target);
        XMStoreFloat3(&eye, XMLoadFloat3(&player.mModel.getPosition()) + target - axes.r[2] * distance);

        camera->setTarget(&player.mModel, targetOffset);
        camera->setUpVector(up);
        camera->setPosition(eye);
        return;
    }

    // 段差で視線が跳ねないよう、視点と注視点に同じ臨界減衰を適用する
    const float targetY = position.y + player.focusHeight();
    if(!mView.eyePlaced) mView.focusY = targetY;
    constexpr float RESPONSE = 16.0f;
    const float decay        = std::exp(-RESPONSE * dt);
    const float error        = mView.focusY - targetY;
    const float change       = (mView.focusSpeed + RESPONSE * error) * dt;
    mView.focusY             = targetY + (error + change) * decay;
    mView.focusSpeed         = (mView.focusSpeed - RESPONSE * change) * decay;
    camera->setTarget(&player.mModel, mView.focusY - player.mModel.getPosition().y);

    const XMVECTOR focus   = XMVectorSet(position.x, mView.focusY, position.z, 0);
    const float horizontal = std::cos(mView.pitch);
    const auto direction   = [&](float yaw)
    {
        return XMVectorSet(-std::sin(yaw) * horizontal, std::sin(mView.pitch), -std::cos(yaw) * horizontal, 0);
    };
    const auto available = [&](FXMVECTOR back)
    {
        return CollisionSystem::cameraDistance(focus, back, mView.distance);
    };
    constexpr float STEP = XM_PI / 60.0f;

    // 開始時の背面方向へ最短の弧を描き、旋回の両端で減速する
    const bool turning = mView.rearTurnTime > 0.0f;

    if(turning)
    {
        constexpr float TURN_DURATION = 0.2f;
        const float t                 = (std::min)(mView.rearTurnTime / TURN_DURATION, 1.0f);
        mView.yaw                     = XMScalarModAngle(mView.rearTurnStart + mView.rearTurnArc * t * t * (3.0f - 2.0f * t));
        mView.rearTurnTime            = t >= 1.0f ? 0.0f : mView.rearTurnTime + dt;
    }

    const auto back = direction(mView.yaw);
    float limit     = available(back);
    bool retract    = false;

    if(limit < mView.distance - 0.001f)
    {
        // 投影行列の横倍率から水平画角の半分を求め、左右の画面端まで調べる
        const float halfFovX = std::atan2(1.0f, XMVectorGetX(camera->getProjectionMatrix().r[0]));
        const int steps      = static_cast<int>(std::ceil(halfFovX / STEP));
        bool keepYaw         = false;

        for(int i = 1; i <= steps; ++i)
        {
            const float offset = (std::min)(i * STEP, halfFovX);
            if(available(direction(mView.yaw - offset)) >= mView.distance - 0.001f ||
                available(direction(mView.yaw + offset)) >= mView.distance - 0.001f)
            {
                keepYaw = true;
                break;
            }
        }

        retract = CollisionSystem::cameraOccluded(focus, back, mView.distance);
        if(keepYaw && !retract)
        {
            // 両側を見通せる細い柱だけを距離判定から外し、背後の壁までの距離は守る
            const auto side   = XMVectorSet(std::cos(mView.yaw), 0, -std::sin(mView.yaw), 0) * 0.24f;
            const float left  = CollisionSystem::cameraDistance(focus - side, back, mView.distance);
            const float right = CollisionSystem::cameraDistance(focus + side, back, mView.distance);
            const float open  = (std::min)(left, right);
            if(mView.eyePlaced) limit = (std::max)(limit, open);
        }
    }

    // 旋回中は入力先と実際のカメラ位置の両方から遮蔽を調べる
    bool hidden = false;

    if(mView.eyePlaced)
    {
        const auto ray     = XMLoadFloat3(&camera->getPosition()) - focus;
        const float length = XMVectorGetX(XMVector3Length(ray));

        if(length > 0.2f && CollisionSystem::cameraOccluded(focus, ray / length, length))
        {
            hidden  = true;
            retract = true;
            limit   = (std::min)(limit, CollisionSystem::cameraDistance(focus, ray / length, length));
        }
    }

    // 遮蔽や接近が続いた場合は操作中でも視点を戻す
    if(mView.eyePlaced && !turning)
    {
        const auto desiredEye = focus + back * mView.distance;
        const float coverage  = CollisionSystem::cameraCoverage(desiredEye, focus, CAMERA_SETTINGS.playerHalfWidth);
        const bool blocked    = coverage >= CAMERA_SETTINGS.coverageThreshold;
        mView.blockedTime     = blocked ? mView.blockedTime + dt : 0.0f;
        if(mView.turnHold > 0.0f) mView.turnHold = (std::max)(0.0f, mView.turnHold - dt);
        if(mView.blockedTime >= CAMERA_SETTINGS.blockedDuration && !manualCamera && mView.rearTurnTime <= 0.0f &&
            (mView.turnHold <= 0.0f || coverage >= CAMERA_SETTINGS.coverageThreshold))
        {
            // 小さい回転角から左右を探索し、移動先でも遮蔽率と球の接触を確認する
            float target    = mView.yaw;
            float bestAngle = XM_PI;

            for(int i = 1; i <= 90; ++i)
            {
                for(int sign : {mView.turnSign == 0 ? -1 : mView.turnSign, mView.turnSign == 0 ? 1 : -mView.turnSign})
                {
                    const float angle       = sign * i * XM_PI / 180.0f;
                    const float yaw         = XMScalarModAngle(mView.yaw + angle);
                    const auto candidateEye = focus + direction(yaw) * mView.distance;

                    // 移動先と経路の遮蔽判定
                    const float candidateCoverage = CollisionSystem::cameraCoverage(candidateEye, focus, CAMERA_SETTINGS.playerHalfWidth);
                    const auto path               = candidateEye - XMLoadFloat3(&camera->getPosition());
                    float hitFraction             = 1.0f;
                    if(candidateCoverage >= CAMERA_SETTINGS.coverageThreshold ||
                        CollisionSystem::cameraBlockedIgnoring(XMLoadFloat3(&camera->getPosition()), path, hitFraction)) continue;

                    target         = yaw;
                    bestAngle      = std::abs(angle);
                    mView.turnSign = sign;
                    break;
                }

                if(bestAngle < XM_PI) break;
            }

            if(bestAngle < XM_PI)
            {
                mView.rearTurnStart = mView.yaw;
                mView.rearTurnArc   = XMScalarModAngle(target - mView.yaw);
                mView.rearTurnTime  = dt;
                mView.turnHold      = CAMERA_SETTINGS.directionHold;
            }
            else
            {
                // 回り込める候補が無いときは希望位置まで球を飛ばして距離を詰める
                limit   = CollisionSystem::cameraDistance(focus, back, mView.distance);
                retract = true;
            }

            mView.blockedTime = 0.0f;
        }
    }

    // 回り込み後も壁の裏に残った場合は、通常の速度制限を保って復帰する
    if(turning && mView.rearTurnTime == 0.0f && hidden) mView.returningEye = true;
    if(mView.returningEye) limit = available(back);
    limit = (std::max)(0.2f, limit);

    // 角をかすめたときは、見通しが安定してからカメラを引く
    if(limit < mView.eyeDistance - 0.02f) mView.extendDelay = 0.12f;
    else mView.extendDelay = (std::max)(0.0f, mView.extendDelay - dt);
    if(mView.extendDelay > 0.0f) limit = (std::min)(limit, mView.eyeDistance);
    const float rate = limit < mView.eyeDistance ? CAMERA_SETTINGS.retractRate : CAMERA_SETTINGS.extendRate;
    float distance   = mView.eyeDistance + (limit - mView.eyeDistance) * (1.0f - std::exp(-rate * dt));

    // 旋回中は半径を広げず、回り込んでから通常の距離に戻す
    if(turning) distance = (std::min)(distance, mView.eyeDistance);
    if(!mView.eyePlaced) distance = (std::min)(distance, limit);
    XMFLOAT3 eye;
    XMStoreFloat3(&eye, focus + back * distance);
    eye.y                     = (std::max)(eye.y, position.y + 0.15f);
    constexpr float EYE_SPEED = 10.0f;

    if(mView.eyePlaced)
    {
        const auto& start = camera->getPosition();
        const auto origin = XMLoadFloat3(&start);
        auto move         = XMLoadFloat3(&eye) - origin;

        // 旋回時に内側を横切らないように角度と距離を別々に補間
        const float maxTravel = EYE_SPEED * dt;

        if(XMVectorGetX(XMVector3LengthSq(move)) > maxTravel * maxTravel)
        {
            const auto offset  = origin - focus;
            const float radius = XMVectorGetX(XMVector3Length(offset));

            if(radius > CAMERA_SETTINGS.minimumDistance && !mView.recoveringView)
            {
                const float yaw        = std::atan2(-XMVectorGetX(offset), -XMVectorGetZ(offset));
                const float pitch      = std::asin(std::clamp(XMVectorGetY(offset) / radius, -1.0f, 1.0f));
                const float yawDelta   = XMScalarModAngle(mView.yaw - yaw);
                const float pitchDelta = mView.pitch - pitch;
                const float angle      = std::hypot(yawDelta, pitchDelta);

                // 高速ドラッグでも衝突判定の区間が長くなりすぎないようにする
                const float maxAngle   = (std::min)(12.0f * dt, XM_PI / 12.0f);
                const float fraction   = angle > maxAngle ? maxAngle / angle : 1.0f;
                const float nextYaw    = yaw + yawDelta * fraction;
                const float nextPitch  = pitch + pitchDelta * fraction;
                const float nextRadius = radius + std::clamp(distance - radius, -maxTravel, maxTravel);

                const float horizontalRadius = std::cos(nextPitch) * nextRadius;
                const auto next              = XMVectorSet(-std::sin(nextYaw) * horizontalRadius,
                    (std::max)(std::sin(nextPitch) * nextRadius, position.y + 0.15f - mView.focusY),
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
        if(!mView.returningEye && ((mView.recoveringView && CollisionSystem::cameraBlocked(start, path, contact)) ||
            CollisionSystem::cameraBlocked(start, delta, contact)))
        {
            const auto normal    = XMLoadFloat3(&contact);
            mView.recoveringView = mView.recoveringView || hidden;
            retract              = retract || mView.recoveringView;

            // 斜めの経路が壁に当たるときは、今の視線に沿って先に距離を縮める
            const auto radial     = focus - origin;
            const float remaining = XMVectorGetX(XMVector3Length(radial)) - limit;

            if(retract && remaining > 0.001f)
            {
                const float step  = (std::min)(remaining * (1.0f - std::exp(-12.0f * dt)), EYE_SPEED * dt);
                const auto inward = XMVector3Normalize(radial) * step;
                XMStoreFloat3(&delta, XMVector3Normalize(radial) * remaining);
                XMFLOAT3 obstacle;

                if(!CollisionSystem::cameraBlocked(start, delta, obstacle))
                {
                    XMStoreFloat3(&eye, origin + inward);
                    mView.eyeStuckTime = 0.0f;
                    camera->setPosition(eye);
                    mView.eyeDistance = XMVectorGetX(XMVector3Length(radial)) - step;
                    return;
                }
            }

            // 壁の裏にいる場合は、見通しが戻る最寄りの縁に沿って移動する
            const auto requested = move;

            if(mView.recoveringView)
            {
                const auto tangent  = XMVector3Normalize(XMVector3Cross(g_XMIdentityR1, normal));
                const auto vertical = XMVector3Cross(normal, tangent);
                bool found          = false;

                for(float span = 0.25f; span <= mView.distance && !found; span += 0.25f)
                {
                    for(const auto& axis : {tangent, -tangent, vertical, -vertical})
                    {
                        const auto ray     = origin + axis * span - focus;
                        const float length = XMVectorGetX(XMVector3Length(ray));
                        if(length < 0.2f || CollisionSystem::cameraDistance(focus, ray / length, length) < length - 0.001f) continue;

                        XMStoreFloat3(&delta, axis * span);
                        XMFLOAT3 obstacle;
                        if(CollisionSystem::cameraBlocked(start, delta, obstacle)) continue;

                        XMFLOAT3 corner;
                        XMStoreFloat3(&corner, origin + axis * span);
                        XMStoreFloat3(&delta, -ray * (std::max)(0.0f, 1.0f - limit / length));
                        if(CollisionSystem::cameraBlocked(corner, delta, obstacle)) continue;

                        move  = axis * (std::min)(span, 5.0f * dt);
                        found = true;
                        break;
                    }
                }
            }

            XMStoreFloat3(&delta, move);
            const auto slid = CollisionSystem::slideCamera(start, delta);
            move            = XMLoadFloat3(&slid) - origin;

            // 複数の面に挟まれて目標へ進めない場合だけ、キャラクター側から視点を取り直す
            const float progress    = XMVectorGetX(XMVector3Dot(move, requested));
            const float requestedSq = XMVectorGetX(XMVector3LengthSq(requested));
            const bool stuck        = XMVectorGetX(XMVector3LengthSq(XMLoadFloat3(&path))) > 0.01f
                && progress < requestedSq * 0.1f;
            mView.eyeStuckTime = stuck ? mView.eyeStuckTime + dt : 0.0f;
            if(mView.eyeStuckTime >= 0.25f) mView.returningEye = true;
        }
        else
        {
            mView.recoveringView = false;
            mView.eyeStuckTime   = 0.0f;
        }

        if(mView.returningEye)
        {
            // 隙間から抜ける途中で追従先へ引き返さないよう、安全な位置まで移動を続ける
            XMFLOAT3 center;
            XMStoreFloat3(&center, focus);
            XMStoreFloat3(&delta, XMLoadFloat3(&eye) - focus);
            const auto safe    = CollisionSystem::cameraPosition(center, delta);
            const auto offset  = XMLoadFloat3(&safe) - origin;
            mView.returningEye = XMVectorGetX(XMVector3Length(offset)) > EYE_SPEED * dt;
            move               = XMVector3ClampLength(offset, 0.0f, EYE_SPEED * dt);
        }

        XMStoreFloat3(&eye, origin + move);
        distance = XMVectorGetX(XMVector3Length(XMLoadFloat3(&eye) - focus));
    }

    mView.eyePlaced   = true;
    mView.eyeDistance = distance;
    camera->setPosition(eye);
}
