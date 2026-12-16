#include "Character.h"
#include "PrimitiveModel.h"
#include "SkinnedModel.h"
#include "StreetCollision.h"
#include <algorithm>
#include <cmath>

using namespace Ark::Scene;

Character::Character(Model& model, const CharacterSettings& settings)
    : mModel(model), mSkinned(dynamic_cast<SkinnedModel*>(&model)), mSettings(settings)
{
    mSpawn = model.getPosition();
    mFacing = XMScalarModAngle(model.getRotation().y - (mSkinned ? XM_PI : 0.0f));
    // 静的モデルは全メッシュの境界から足元と注視点を求める
    if(!mSkinned && model.getMeshes() && !model.getMeshes()->empty())
    {
        const auto& meshes = *model.getMeshes();
        BoundingBox box = meshes.front().bounds;
        for(size_t i = 1; i < meshes.size(); ++i)
        {
            BoundingBox::CreateMerged(box, box, meshes[i].bounds);
        }
        const auto& scale = model.getScale();
        mRadiusX = std::abs(scale.x) * box.Extents.x;
        mRadiusZ = std::abs(scale.z) * box.Extents.z;
        mFocusHeight = std::abs(scale.y) * box.Extents.y;
        mHeight = 2.0f * mFocusHeight;
        mOriginHeight = mFocusHeight - scale.y * box.Center.y;
        place(mSpawn);
    }
}

bool Character::acceptsUser() const
{
    return control() == CharacterControl::User || control() == CharacterControl::Both;
}

bool Character::isControlled() const
{
    return acceptsUser() || control() == CharacterControl::Program;
}

bool Character::submit(const CharacterCommand& command)
{
    if(control() != CharacterControl::Program && control() != CharacterControl::Both) return false;
    if(!std::isfinite(command.x) || !std::isfinite(command.z)) return false;
    mPending = command;
    return true;
}

XMFLOAT3 Character::feet() const
{
    auto position = mModel.getPosition();
    position.y -= mOriginHeight;
    return position;
}

void Character::place(const XMFLOAT3& feet)
{
    mModel.setPosition({feet.x, feet.y + mOriginHeight, feet.z});
}

bool Character::setup(const StreetCollision* streets)
{
    if(streets)
    {
        mSpawn.y = streets->groundAt(mSpawn, 0.0f);
        if(mSpawn.y < -10 || streets->blocked(mSpawn)) return false;
    }
    place(mSpawn);
    return true;
}

void Character::update(float dt, const CharacterCommand& input, const StreetCollision* streets)
{
    using Motion = SkinnedModel::Motion;
    // 両方を受け付ける場合も1フレームに適用する指示は1つだけ
    const auto command = mPending.value_or(input);
    mPending.reset();
    const bool moving = command.x != 0.0f || command.z != 0.0f;
    const bool run = command.run;
    auto position = feet();
    const auto previous = position;
    if(moving)
    {
        const float heading = std::atan2(command.x, command.z);
        const float turn = XMScalarModAngle(heading - mFacing);
        mFacing = XMScalarModAngle(mFacing + std::clamp(turn, -dt * 12.0f, dt * 12.0f));
        const float travel = (run ? 4.6f : 1.65f) * dt;
        position.x += std::sin(heading) * travel;
        position.z += std::cos(heading) * travel;
        if(streets) position = streets->slide(previous, position);
    }

    if(mAirTime == 0.0f && command.jump)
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
    float ground = streets ? streets->groundAt({position.x, oldY, position.z}, mAirTime > 0 ? 0.01f : StreetCollision::STEP_HEIGHT) : -1000.0f;
    for(const auto* model : ObjectManager::getModels())
    {
        const auto* part = dynamic_cast<const PrimitiveModel*>(model);
        if(!part || part->isCharacter() || !part->getProcessFlag() || part->getDeleteFlag()) continue;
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
        const float px = halfX + mRadiusX - std::abs(dx);
        const float pz = halfZ + mRadiusZ - std::abs(dz);
        if(px <= 0 || pz <= 0) continue;
        if(oldY + stepHeight >= top - 0.001f) ground = (std::max)(ground, top);
        else if(position.y + mHeight > bottom)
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
    const bool advancing = moving && (std::abs(previous.x - position.x) + std::abs(previous.z - position.z) > 0.0001f);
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
    place(position);
    mModel.setRotation(0, mFacing + (mSkinned ? XM_PI : 0.0f), 0);
    if(mSkinned) mSkinned->animate(motion, dt);
}
