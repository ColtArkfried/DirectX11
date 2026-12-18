#include "../Scene.h"
#include "../Control.h"
#include "../Utility.h"
#include "../Display.h"
#include <stdexcept>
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
    setType(ObjectType::eCharacter);
}

// -------------------------------------------------------------------
// モデルの配置とメッシュから初期位置と判定範囲を求める
// -------------------------------------------------------------------
void Character::setup(void)
{
    auto& model = mModel;
    if(model.mCharacter) throw std::logic_error("Character already attached");

    model.mCharacter = this;
    mSpawn           = model.getPosition();
    mFacing          = XMScalarModAngle(model.getRotation().y - (mSkinned ? XM_PI : 0.0f));

    // 補正は移動方向とカメラの初期角度を決めた後に適用する
    if(mSettings.modelYaw != 0.0f)
    {
        auto rotation = model.getRotation();
        rotation.y += mSettings.modelYaw;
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
        mRadiusX          = std::abs(scale.x) * box.Extents.x;
        mRadiusZ          = std::abs(scale.z) * box.Extents.z;
        mFocusHeight      = std::abs(scale.y) * box.Extents.y;
        mHeight           = 2.0f * mFocusHeight;
        mOriginHeight     = mFocusHeight - scale.y * box.Center.y;
    }

    place(mSpawn);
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
    mPending->throttle = std::clamp(command.throttle, 0.0f, 3.0f);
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
    mPosition = feet;
    mIsDirty  = false;
    mModel.setPosition({feet.x, feet.y + mOriginHeight, feet.z});
}

// -------------------------------------------------------------------
// キャラクターの初期配置
// -------------------------------------------------------------------
bool Character::spawn(bool city)
{
    mCity = city;

    // 追尾を始める前の姿勢と巡航速度
    if(mSettings.flight)
    {
        const auto& flight = SceneBuilder::getFlightSettings();
        mFlightSpeed       = flight.enabled ? flight.cruiseSpeed : 0.0f;
        mTurnRate          = 0.0f;
        mPitchRate         = 0.0f;
        XMStoreFloat4(&mFlightOrientation, XMQuaternionRotationRollPitchYaw(mModel.getRotation().x, mFacing, 0));
    }

    // 復帰地点の高さ補正
    if(city && !mSettings.flight)
    {
        mSpawn.y = CollisionSystem::groundAt(mSpawn, 0.0f);
        if(mSpawn.y < -10 || CollisionSystem::blocked(mSpawn)) return false;
    }

    place(mSpawn);
    return true;
}

// -------------------------------------------------------------------
// 操作命令を受け取り、モデルより先に位置を更新
// -------------------------------------------------------------------
void Character::update(void)
{
    if(!mModel.getProcessFlag() || mModel.getDeleteFlag()) return;

    // BaseObject から指定された位置は足元として反映する
    if(mIsDirty) place(mPosition);
    else mPosition = feet();
    if(!isControlled()) return;

    const float dt   = Display::FrameController::getSimulationDeltaTime();
    bool attack      = false;
    const auto input = CharacterController::command(*this, dt, attack);
    move(dt, input);

    if(isEnemy())
    {
        const bool fire = attack && SceneBuilder::getFlightSettings().enabled;
        updateWeapons(dt, attack, false, fire ? CharacterController::player() : nullptr);
    }
}

// -------------------------------------------------------------------
// モデルと追尾中のミサイルから参照を外す
// -------------------------------------------------------------------
void Character::cleanup(void)
{
    if(mModel.mCharacter != this) return;

    CharacterController::forget(&mModel);
    EffectSystem::forgetTarget(this);
    mModel.mCharacter = nullptr;
}

// -------------------------------------------------------------------
// キャラクターの移動とモーション更新
// -------------------------------------------------------------------
void Character::move(float dt, const CharacterCommand& input)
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
        mFlightVelocity    = {};

        if(length > 0.0f)
        {
            const float speed = (run ? 24.0f : 8.0f) * command.throttle;
            const auto start  = XMLoadFloat3(&position);
            const auto axis   = XMVectorSet(command.x, command.y, command.z, 0);
            auto next         = start + axis * (speed * dt / length);

            // 境界に沿う方向の移動は残す
            const auto& bounds = SceneBuilder::getFlightSettings().mapHalfExtents;
            if(bounds)
            {
                const auto limit = XMLoadFloat3(&*bounds);
                next             = XMVectorClamp(next, -limit, limit);
            }

            if(dt > 0.0f) XMStoreFloat3(&mFlightVelocity, (next - start) / dt);
            XMStoreFloat3(&position, next);
            place(position);

            mFacing           = moving ? std::atan2(command.x, command.z) : 0.0f;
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
        mFacing             = XMScalarModAngle(mFacing + std::clamp(turn, -dt * 12.0f, dt * 12.0f));
        const float travel  = (run ? 4.6f : 1.65f) * dt;
        position.x += std::sin(heading) * travel;
        position.z += std::cos(heading) * travel;
        if(mCity) position = CollisionSystem::slide(previous, position);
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
    const float stepHeight = moving && mAirTime == 0.0f && mVelocity <= 0.0f ? CollisionSystem::STEP_HEIGHT : 0.0f;

    float ground = CollisionSystem::resolveGround(*this, position, oldY, stepHeight, mCity);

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

// -------------------------------------------------------------------
// ブースト残量と飛行速度を更新し、操縦入力から機体の姿勢を求める
// -------------------------------------------------------------------
CharacterCommand Character::steer(float dt, const FlightInput& input, const Character* enemy)
{
    const auto& flight = SceneBuilder::getFlightSettings();
    if(input.switchWeapon) mUseMissiles = !mUseMissiles;

    // 残量がなくなったらShiftを離して回復を待つ
    if(!input.boost && mBoostCharge >= 0.2f) mBoostEmpty = false;
    const bool boost = input.boost && !input.brake && !mBoostEmpty;
    if(boost)
    {
        mBoostCharge = (std::max)(0.0f, mBoostCharge - dt / flight.boostDuration);
        if(mBoostCharge <= 0.00001f)
        {
            mBoostCharge = 0.0f;
            mBoostEmpty  = true;
        }
    }
    else
    {
        mBoostCharge = (std::min)(1.0f, mBoostCharge + dt / flight.boostRecovery);
    }

    // 加速と減速
    const float target = input.brake ? flight.minSpeed : boost ? flight.boostSpeed :
        input.accelerate ? flight.maxSpeed : flight.cruiseSpeed;
    mFlightSpeed += (target - mFlightSpeed) * (1.0f - std::exp(-(input.brake ? 5.0f : 2.5f) * dt));
    if(std::abs(target - mFlightSpeed) < 0.008f) mFlightSpeed = target;

    // 減速、巡航、加速、ブーストの各区間で旋回速度を補間
    float turnLimit  = 0.9f;
    float pitchLimit = 1.1f;
    if(flight.enabled)
    {
        const auto rate = [&](float low, float high, float start, float end)
        {
            const float t = std::clamp((mFlightSpeed - low) / (high - low), 0.0f, 1.0f);
            return XMConvertToRadians(std::lerp(start, end, t));
        };

        if(mFlightSpeed <= flight.cruiseSpeed)
        {
            turnLimit = rate(flight.minSpeed, flight.cruiseSpeed, flight.maxTurnSpeed, flight.cruiseTurnSpeed);
        }
        else if(mFlightSpeed <= flight.maxSpeed)
        {
            turnLimit = rate(flight.cruiseSpeed, flight.maxSpeed, flight.cruiseTurnSpeed, flight.fastTurnSpeed);
        }
        else
        {
            turnLimit = rate(flight.maxSpeed, flight.boostSpeed, flight.fastTurnSpeed, flight.minTurnSpeed);
        }
        pitchLimit = turnLimit;
    }

    const float turn   = (flight.enabled ? turnLimit : 0.8f) * input.stick.x;
    const float pitch  = (flight.enabled ? pitchLimit : 1.05f) * input.stick.y;
    const auto current = XMLoadFloat4(&mFlightOrientation);
    const auto basis   = XMMatrixRotationQuaternion(current);
    mTracking          = enemy != nullptr;
    if(!enemy) mTargetId.clear();
    XMVECTOR attitude  = current;

    if(mTracking)
    {
        // 背面飛行でも最短の向きに旋回し、速度ごとの上限を守る
        const auto desired = XMVector3Normalize(enemy->flightCenter() - flightCenter());
        const float angle  = XMVectorGetX(XMVector3AngleBetweenNormals(basis.r[2], desired));
        auto axis          = XMVector3Cross(basis.r[2], desired);
        if(XMVectorGetX(XMVector3LengthSq(axis)) < 0.000001f) axis = basis.r[1];

        const float step        = (std::min)(angle, turnLimit * dt);
        const auto turnToTarget = XMQuaternionRotationAxis(axis, step);

        attitude   = XMQuaternionNormalize(XMQuaternionMultiply(current, turnToTarget));
        mTurnRate  = 0.0f;
        mPitchRate = 0.0f;
    }
    else
    {
        // 手動操縦は機体のローカル軸で回転
        const float turnDemand  = std::clamp(turn + input.mouse.x, -turnLimit, turnLimit);
        const float pitchDemand = std::clamp(pitch + input.mouse.y, -pitchLimit, pitchLimit);

        mTurnRate += (turnDemand - mTurnRate) * (1.0f - std::exp(-2.6f * dt));
        mPitchRate += (pitchDemand - mPitchRate) * (1.0f - std::exp(-3.3f * dt));

        mTurnRate  = std::clamp(mTurnRate, -turnLimit, turnLimit);
        mPitchRate = std::clamp(mPitchRate, -pitchLimit, pitchLimit);

        const auto step = XMQuaternionRotationRollPitchYaw(mPitchRate * dt, mTurnRate * dt, 0);
        attitude        = XMQuaternionNormalize(XMQuaternionMultiply(step, current));
    }
    XMStoreFloat4(&mFlightOrientation, attitude);

    // 機体の傾きを計算(背面飛行を含む)
    const auto axes = XMMatrixRotationQuaternion(attitude);
    XMFLOAT3 forward;
    XMStoreFloat3(&forward, axes.r[2]);

    const float yaw  = std::atan2(forward.x, forward.z);
    const auto right = XMVectorSet(std::cos(yaw), 0, -std::sin(yaw), 0);
    const auto up    = XMVector3Cross(axes.r[2], right);
    const float roll = std::atan2(XMVectorGetX(XMVector3Dot(axes.r[0], up)), XMVectorGetX(XMVector3Dot(axes.r[0], right)));
    const float bank = std::clamp(0.75f * mTurnRate, -0.95f, 0.95f);
    return {forward.x, forward.z, false, false, forward.y, mFlightSpeed / 8.0f, roll - bank};
}

// -------------------------------------------------------------------
// ミサイルの捕捉と発射、フレアの展開
// -------------------------------------------------------------------
void Character::updateWeapons(float dt, bool firing, bool flare, const Character* target)
{
    const auto& flight = SceneBuilder::getFlightSettings();
    const auto origin  = flightCenter();
    const auto& rot    = mModel.getRotation();
    const auto axes    = XMMatrixRotationRollPitchYaw(rot.x, facing(), rot.z);

    mMissileDelay = (std::max)(0.0f, mMissileDelay - dt);
    mFlareDelay   = (std::max)(0.0f, mFlareDelay - dt);
    mFlareTime    = (std::max)(0.0f, mFlareTime - dt);
    mLocked       = false;

    if(flare && mFlareDelay <= 0.0f)
    {
        EffectSystem::deployFlares(origin, axes);
        mFlareDelay = flight.flareReload;
        mFlareTime  = 1.4f;
    }

    // 自機は捕捉円で選択済み。敵機は機首方向で判定
    if(target)
    {
        mLocked = true;
        if(isEnemy())
        {
            const auto delta     = target->flightCenter() - origin;
            const float distance = XMVectorGetX(XMVector3Length(delta));
            mLocked              = distance > 0.001f && distance <= flight.missileRange &&
                XMVectorGetX(XMVector3Dot(axes.r[2], delta)) >= distance * std::cos(XMConvertToRadians(20.0f)) &&
                CollisionSystem::clearFlightPath(origin, delta / distance, distance);
        }

        if(firing && mLocked && mMissileDelay <= 0.0f &&
           EffectSystem::launchMissile(origin, axes.r[2], *target))
        {
            mMissileDelay = isEnemy() ? 8.0f : flight.missileReload;
            firing        = false;
        }
    }

    // ミサイル選択中も機銃の再装填は進める
    updateLasers(dt, firing && !mUseMissiles);
}

// -------------------------------------------------------------------
// レーザーの発射と再装填
// -------------------------------------------------------------------
void Character::updateLasers(float dt, bool firing)
{
    constexpr float INTERVAL    = 0.17f;
    constexpr float RELOAD_TIME = 2.5f;

    // 発射入力がなくても再装填を進める
    if(mFireDelay > 0.0f) mFireDelay -= dt;

    // 残り時間の丸め誤差だけで次のフレームまで待たない
    if(mFireDelay > 0.00001f) return;
    if(mRounds == 0) mRounds = 2 * Character::ROUNDS_PER_WING;

    if(!firing)
    {
        mFireDelay = 0.0f;
        return;
    }

    // クリックを離しても次に発射する翼は変えない
    const float side     = mRounds % 2 == 0 ? -1.0f : 1.0f;
    const auto& rotation = mModel.getRotation();
    const auto axes      = XMMatrixRotationRollPitchYaw(rotation.x, facing(), rotation.z);
    const auto center    = XMLoadFloat3(&mModel.getPosition()) + XMVectorSet(0, focusHeight() - mOriginHeight, 0, 0);
    const auto wing      = center + axes.r[0] * (side * mRadiusX * 0.78f);
    if(!EffectSystem::launchLaser(wing + axes.r[2] * (mRadiusZ * 0.18f), axes.r[2],
        isEnemy() ? ProjectileSide::Enemy : ProjectileSide::Player))
    {
        mFireDelay = 0.0f;
        return;
    }

    if(--mRounds == 0) mFireDelay = RELOAD_TIME;
    else mFireDelay += INTERVAL;
}

// -------------------------------------------------------------------
// キャラクターと描画モデルが共に処理対象か確認
// -------------------------------------------------------------------
bool Character::isActive() const
{
    return getProcessFlag() && !getDeleteFlag() && mModel.getProcessFlag() && !mModel.getDeleteFlag();
}
