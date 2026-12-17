#include "../Scene.h"
#include "../Utility.h"
#include <algorithm>
#include <cmath>

// -------------------------------------------------------------------
// コンストラクタ
// -------------------------------------------------------------------
Character::Character(Model& model, const CharacterSettings& settings)
    : mModel(model)
    , mSkinned(dynamic_cast<SkinnedModel*>(&model))
    , mSettings(settings)
{
    mSpawn  = model.getPosition();
    mFacing = XMScalarModAngle(model.getRotation().y - (mSkinned ? XM_PI : 0.0f));

    // 補正は移動方向とカメラの初期角度を決めた後に適用する
    if(settings.modelYaw != 0.0f)
    {
        auto rotation = model.getRotation();
        rotation.y += settings.modelYaw;
        model.setRotation(rotation);
    }

    // 静的モデルの足元と注視点の設定
    if(!mSkinned && model.getMeshes() && !model.getMeshes()->empty())
    {
        const auto& meshes = *model.getMeshes();
        BoundingBox box    = meshes.front().bounds;

        // 全メッシュの境界ボックスを結合
        for(size_t i = 1; i < meshes.size(); ++i)
        {
            BoundingBox::CreateMerged(box, box, meshes[i].bounds);
        }

        const auto& scale = model.getScale();
        mRadiusX      = std::abs(scale.x) * box.Extents.x;
        mRadiusZ      = std::abs(scale.z) * box.Extents.z;
        mFocusHeight  = std::abs(scale.y) * box.Extents.y;
        mHeight       = 2.0f * mFocusHeight;
        mOriginHeight = mFocusHeight - scale.y * box.Center.y;
        place(mSpawn);
    }
}

// -------------------------------------------------------------------
// 機体とレイの交差判定
// -------------------------------------------------------------------
bool Character::intersectFlightBody(FXMVECTOR start, FXMVECTOR direction, float& distance) const
{
    // 機体のローカル座標で当たり判定
    const auto& rotation = mModel.getRotation();
    const auto inverse   = Utility::inverseRotation(XMMatrixRotationRollPitchYaw(rotation.x, rotation.y, rotation.z));
    const auto center    = XMLoadFloat3(&mModel.getPosition()) + XMVectorSet(0, mFocusHeight - mOriginHeight, 0, 0);
    BoundingBox body;
    body.Center  = {};
    body.Extents = {mRadiusX, mFocusHeight, mRadiusZ};

    return body.Intersects(XMVector3TransformNormal(start - center, inverse),
        XMVector3TransformNormal(direction, inverse), distance);
}

// -------------------------------------------------------------------
// ユーザー操作の可否判定
// -------------------------------------------------------------------
bool Character::acceptsUser() const
{
    return control() == CharacterControl::User || control() == CharacterControl::Both;
}

// -------------------------------------------------------------------
// 操作対象の判定
// -------------------------------------------------------------------
bool Character::isControlled() const
{
    return acceptsUser() || control() == CharacterControl::Program;
}

// -------------------------------------------------------------------
// 次の更新で使用する操作命令の設定
// -------------------------------------------------------------------
bool Character::submit(const CharacterCommand& command)
{
    if(control() != CharacterControl::Program && control() != CharacterControl::Both) return false;
    if(!std::isfinite(command.x) || !std::isfinite(command.z) || !std::isfinite(command.y)) return false;
    if(!std::isfinite(command.throttle) || !std::isfinite(command.bank)) return false;

    mPending = command;
    return true;
}

// -------------------------------------------------------------------
// 足元の座標取得
// -------------------------------------------------------------------
XMFLOAT3 Character::feet() const
{
    auto position = mModel.getPosition();
    position.y -= mOriginHeight;
    return position;
}

// -------------------------------------------------------------------
// 足元を基準にした位置の設定
// -------------------------------------------------------------------
void Character::place(const XMFLOAT3& feet)
{
    mModel.setPosition({feet.x, feet.y + mOriginHeight, feet.z});
}

// -------------------------------------------------------------------
// キャラクターの初期配置
// -------------------------------------------------------------------
bool Character::setup(const StreetCollision* streets)
{
    // 復帰地点の高さ補正
    if(streets && !mSettings.flight)
    {
        mSpawn.y = streets->groundAt(mSpawn, 0.0f);
        if(mSpawn.y < -10 || streets->blocked(mSpawn)) return false;
    }

    place(mSpawn);
    return true;
}

// -------------------------------------------------------------------
// キャラクターの移動とモーション更新
// -------------------------------------------------------------------
void Character::update(float dt, const CharacterCommand& input, const StreetCollision* streets)
{
    using Motion = SkinnedModel::Motion;

    // 両方を受け付ける場合も1フレームに適用する指示は1つだけ
    const auto command = mPending.value_or(input);
    mPending.reset();
    const bool moving = command.x != 0.0f || command.z != 0.0f;
    const bool run    = command.run;
    auto position     = feet();

    if(mSettings.flight)
    {
        // 進行方向と速度を分離し、停止中も機首を動かせるようにする
        const float length = std::hypot(command.x, command.y, command.z);

        if(length > 0.0f)
        {
            const float step = (run ? 24.0f : 8.0f) * std::clamp(command.throttle, 0.0f, 3.0f) * dt / length;
            position.x += command.x * step;
            position.y += command.y * step;
            position.z += command.z * step;
            place(position);
            mFacing = moving ? std::atan2(command.x, command.z) : 0.0f;
            const float pitch = -std::atan2(command.y, std::hypot(command.x, command.z));
            mModel.setRotation(pitch, mFacing + mSettings.modelYaw + (mSkinned ? XM_PI : 0.0f), command.bank);
        }

        return;
    }

    const auto previous = position;
    if(moving)
    {
        const float heading = std::atan2(command.x, command.z);
        const float turn    = XMScalarModAngle(heading - mFacing);
        mFacing = XMScalarModAngle(mFacing + std::clamp(turn, -dt * 12.0f, dt * 12.0f));
        const float travel = (run ? 4.6f : 1.65f) * dt;
        position.x += std::sin(heading) * travel;
        position.z += std::cos(heading) * travel;
        if(streets) position = streets->slide(previous, position);
    }

    // 空中での再ジャンプを防ぐ
    if(mAirTime == 0.0f && command.jump)
    {
        mVelocity = 5.3f;
        mLanding  = 0.0f;
    }

    const float oldY = position.y;
    position.y += (mVelocity - 6.0f * dt) * dt;
    mVelocity -= 12.0f * dt;

    // 接地中だけ足元から一段分の高さまで上面に乗れるようにする
    const float stepHeight = moving && mAirTime == 0.0f && mVelocity <= 0.0f ? StreetCollision::STEP_HEIGHT : 0.0f;

    // 水平な床と直方体の上面に着地し、側面では水平移動だけを押し戻す
    float ground = streets ? streets->groundAt({position.x, oldY, position.z}, mAirTime > 0 ? 0.01f : StreetCollision::STEP_HEIGHT) : -1000.0f;

    // 補正した機体の向きに合わせ、水平面の判定幅と奥行きを求める
    float radiusX = mRadiusX;
    float radiusZ = mRadiusZ;

    if(mSettings.modelYaw != 0.0f)
    {
        const float yaw    = mFacing + mSettings.modelYaw;
        const float sine   = std::abs(std::sin(yaw));
        const float cosine = std::abs(std::cos(yaw));
        radiusX = cosine * mRadiusX + sine * mRadiusZ;
        radiusZ = sine * mRadiusX + cosine * mRadiusZ;
    }

    for(const auto* model : ObjectManager::getModels())
    {
        const auto* part = dynamic_cast<const PrimitiveModel*>(model);
        if(!part || part->isCharacter() || !part->getProcessFlag() || part->getDeleteFlag()) continue;

        const auto& center = part->getPosition();
        const auto& scale  = part->getScale();
        const float halfX  = std::abs(scale.x) * 0.5f;
        const float halfZ  = std::abs(scale.z) * 0.5f;
        const float dx     = position.x - center.x;
        const float dz     = position.z - center.z;

        if(part->isFloor())
        {
            if(std::abs(dx) <= halfX && std::abs(dz) <= halfZ)
                ground = (std::max)(ground, center.y);
            continue;
        }

        if(!part->isCube()) continue;
        const float top    = center.y + std::abs(scale.y) * 0.5f;
        const float bottom = 2.0f * center.y - top;
        const float px     = halfX + radiusX - std::abs(dx);
        const float pz     = halfZ + radiusZ - std::abs(dz);
        if(px <= 0 || pz <= 0) continue;
        if(oldY + stepHeight >= top - 0.001f) ground = (std::max)(ground, top);
        else if(position.y + mHeight > bottom)
        {
            if(px < pz) position.x += std::copysign(px, dx);
            else position.z += std::copysign(pz, dz);
        }
    }

    // 落下時の復帰処理
    if(position.y < -10.0f)
    {
        position = mSpawn;
        ground   = mSpawn.y;
    }

    // 壁に阻まれたときは入力があっても待機モーションにする
    const bool advancing = moving && (std::abs(previous.x - position.x) + std::abs(previous.z - position.z) > 0.0001f);
    Motion motion        = advancing ? (run ? Motion::Run : Motion::Walk) : Motion::Idle;

    // 着地判定とモーションの切り替え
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
    mModel.setRotation(0, mFacing + (mSkinned ? XM_PI : 0.0f) + mSettings.modelYaw, 0);
    if(mSkinned) mSkinned->animate(motion, dt);
}
