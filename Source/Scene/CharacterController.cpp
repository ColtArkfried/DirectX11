#include "CharacterController.h"
#include "PrimitiveModel.h"
#include "../Device/Input.h"

using namespace Ark::Scene;
using Ark::Device::Input;

bool CharacterController::setup()
{
    mCamera = ObjectManager::getMainCamera();
    if(!mCamera) return false;
    mPlayer = ObjectManager::createObject<SkinnedModel>();
    if(!mPlayer->loadCharacter())
    {
        DUMP(L"キャラクターのモデル、テクスチャ、モーションの読み込みに失敗しました");
        return false;
    }
    mPlayer->setPosition(0, 0, -2);
    mCamera->setTarget(mPlayer, 1.0f);
    mLastUpdate = std::chrono::steady_clock::now();
    return true;
}

void CharacterController::update()
{
    using Motion = SkinnedModel::Motion;
    const auto now = std::chrono::steady_clock::now();
    const float dt = (std::min)(0.05f, std::chrono::duration<float>(now - mLastUpdate).count());
    mLastUpdate = now;

    if(Input::isMouseDown(Device::MouseButton::eRight))
    {
        const auto delta = Input::getMouseDelta();
        mYaw = XMScalarModAngle(mYaw + delta.x * 0.005f);
        mPitch = std::clamp(mPitch + delta.y * 0.005f, -0.15f, 1.1f);
    }
    mDistance = std::clamp(mDistance - Input::getMouseWheelDelta() * 0.4f, 2.3f, 8.0f);

    // カメラの水平角を基準に入力方向を決め、斜め移動でも速度を一定にする
    const int x = Input::isKeyDown('D') - Input::isKeyDown('A');
    const int z = Input::isKeyDown('W') - Input::isKeyDown('S');
    const bool moving = x || z;
    const bool run = Input::isKeyDown(VK_SHIFT);
    auto position = mPlayer->getPosition();
    if(moving)
    {
        const float heading = mYaw + std::atan2(static_cast<float>(x), static_cast<float>(z));
        const float turn = XMScalarModAngle(heading - mFacing);
        mFacing = XMScalarModAngle(mFacing + std::clamp(turn, -dt * 12.0f, dt * 12.0f));
        const float travel = (run ? 4.6f : 1.65f) * dt;
        position.x += std::sin(heading) * travel;
        position.z += std::cos(heading) * travel;
    }

    if(mAirTime == 0.0f && Input::isKeyTrigger(VK_SPACE))
    {
        mVelocity = 5.3f;
        mLanding = 0.0f;
    }
    const float oldY = position.y;
    position.y += (mVelocity - 6.0f * dt) * dt;
    mVelocity -= 12.0f * dt;

    // 水平な床と直方体の上面に着地し、側面では水平移動だけを押し戻す
    constexpr float RADIUS = 0.36f;
    float ground = -1000.0f;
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
        if(oldY >= top - 0.001f) ground = (std::max)(ground, top);
        else if(position.y + 1.75f > bottom)
        {
            if(px < pz) position.x += std::copysign(px, dx);
            else position.z += std::copysign(pz, dz);
        }
    }

    if(position.y < -10.0f)
    {
        position = {0, 0, -2};
        ground = 0.0f;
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

    // 注視点とカメラの間に壁がある場合は、手前までカメラを寄せる
    const XMVECTOR focus = XMLoadFloat3(&position) + g_XMIdentityR1;
    const float horizontal = std::cos(mPitch);
    const auto direction = [&](float yaw)
    {
        return XMVectorSet(-std::sin(yaw) * horizontal, std::sin(mPitch), -std::cos(yaw) * horizontal, 0);
    };
    const auto available = [&](FXMVECTOR back)
    {
        float distance = mDistance;
        for(const auto* model : ObjectManager::getModels())
        {
            const auto* part = dynamic_cast<const PrimitiveModel*>(model);
            if(!part || !part->isCube() || !part->getProcessFlag() || part->getDeleteFlag()) continue;
            BoundingBox box;
            box.Center = part->getPosition();
            XMStoreFloat3(&box.Extents, XMVectorAbs(XMLoadFloat3(&part->getScale())) * 0.5f);
            float hit;
            if(box.Intersects(focus, back, hit)) distance = (std::min)(distance, hit - 0.15f);
        }
        return distance;
    };

    // 壁に押されて体内に入る場合は、左右の近い角度から見通せる位置を探す
    float distance = available(direction(mYaw));
    constexpr float MIN_DISTANCE = 2.15f;
    const float desired = mYaw;
    for(int i = 1; i <= 18 && distance < MIN_DISTANCE; ++i)
    {
        for(float sign : {-1.0f, 1.0f})
        {
            const float angle = desired + sign * i * XM_PI / 18.0f;
            const float candidate = available(direction(angle));
            if(candidate > distance)
            {
                mYaw = XMScalarModAngle(angle);
                distance = candidate;
            }
            if(distance >= MIN_DISTANCE) break;
        }
    }
    const XMVECTOR back = direction(mYaw);
    XMFLOAT3 eye;
    XMStoreFloat3(&eye, focus + back * distance);
    eye.y = (std::max)(eye.y, 0.15f);
    mCamera->setPosition(eye);
}
