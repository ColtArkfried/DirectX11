#include "../Scene.h"
#include "../Control.h"
#include "../Utility.h"
#include "../Device.h"
#include "../Display.h"

using Ark::Device::Input;

// -------------------------------------------------------------------
// 操作対象と追従カメラの初期設定
// -------------------------------------------------------------------
bool CharacterController::setup(bool city, const WString& shaderPath, bool useFallback)
{
    CollisionSystem::clearTerrain();

    mPlayer  = nullptr;
    mInputX  = 0;
    mInputZ  = 0;
    mMoveYaw = 0.0f;

    auto* camera = ObjectManager::getMainCamera();

    bool autoSpawned = false;
    Model* first     = nullptr;
    Model* legacy    = nullptr;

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
        if(!camera) return false;
        if(legacy)
        {
            legacy->getCharacter()->mSettings.control = CharacterControl::User;
            mPlayer = legacy;
        }
        else
        {
            auto* skinned = ObjectManager::createObject<SkinnedModel>();
            if(!skinned->loadCharacter(shaderPath)) return false;

            skinned->setPosition(city ? camera->getPosition() : XMFLOAT3(0, 0, -2));
            skinned->setRotation(0, XM_PI, 0);
            ObjectManager::createObject<Character>(*skinned, CharacterSettings{{}, CharacterControl::User});
            mPlayer     = skinned;
            autoSpawned = true;
        }
    }

    if(!mPlayer && !first) return true;
    if(mPlayer && !camera)
    {
        DUMP(L"ユーザー操作には Camera が必要です");
        return false;
    }

    // 固定の地形だけを当たり判定に登録
    const auto* reference = (mPlayer ? mPlayer : first)->getCharacter();
    const float streetY   = reference->feet().y - (city && autoSpawned ? 1.62f : 0.0f);

    for(auto* model : ObjectManager::getModels())
    {
        if(model->isCharacter() || model->getDeleteFlag() || !model->getProcessFlag()) continue;
        if(city)
        {
            if(auto* street = dynamic_cast<TextureModel*>(model)) CollisionSystem::addTerrain(*street, streetY);
        }

        else if(auto* part = dynamic_cast<PrimitiveModel*>(model))
        {
            if(part->isCube() || part->isFloor()) CollisionSystem::addTerrain(*part, streetY);
        }
    }

    for(auto* character : ObjectManager::getCharacters())
    {
        if(!character->isControlled() || character->getDeleteFlag() || character->getModel().getDeleteFlag()) continue;
        if(!character->spawn(city))
        {
            DUMP(L"街の開始地点に立てません: %ls", character->id().c_str());
            return false;
        }
    }

    if(mPlayer)
    {
        const auto* player = mPlayer->getCharacter();
        mMoveYaw           = player->facing();
        CameraController::setup(*player, city);
    }

    return true;
}

// -------------------------------------------------------------------
// 破棄されるモデルを操作対象から外す
// -------------------------------------------------------------------
void CharacterController::forget(const Model* model)
{
    if(mPlayer != model) return;

    if(auto* camera = ObjectManager::getMainCamera()) camera->setTarget(nullptr);
    mPlayer = nullptr;
}

// -------------------------------------------------------------------
// 指定したキャラクターに操作命令を渡す
// -------------------------------------------------------------------
bool CharacterController::submit(const WString& id, const CharacterCommand& command)
{
    if(id.empty()) return false;

    for(auto* character : ObjectManager::getCharacters())
    {
        if(character->id() == id && character->isActive())
        {
            return character->submit(command);
        }
    }

    return false;
}

// -------------------------------------------------------------------
// 捕捉円内で画面中央に最も近い敵機を選択
// -------------------------------------------------------------------
const Character* CharacterController::selectTarget(Character& pilot, bool tracking)
{
    const auto* camera = ObjectManager::getMainCamera();
    if(!camera) return nullptr;

    const auto& flight        = SceneBuilder::getFlightSettings();
    const float range         = tracking ? flight.detectionRange : flight.missileRange;
    const auto origin         = pilot.flightCenter();
    const auto viewProjection = camera->getViewMatrix() * camera->getProjectionMatrix();

    const Character* target = nullptr;
    float best              = FLT_MAX;
    for(const auto* enemy : ObjectManager::getCharacters())
    {
        if(!enemy->isEnemy() || !enemy->isActive()) continue;

        // 追尾中は別の敵機にロックを移さない
        if(pilot.mTracking && !tracking && pilot.mTargetId != enemy->id()) continue;

        const auto center    = enemy->flightCenter();
        const auto delta     = center - origin;
        const float distance = XMVectorGetX(XMVector3Length(delta));
        if(distance < 0.001f || distance > range) continue;

        // 追尾の継続時だけ捕捉円の外を許可する
        if(tracking && pilot.mTracking && pilot.mTargetId == enemy->id()) return enemy;

        XMFLOAT4 clip;
        XMStoreFloat4(&clip, XMVector3Transform(center, viewProjection));
        const float offset = camera->screenDistance(clip);
        if(offset > Character::TARGET_RADIUS || offset >= best) continue;
        if(!CollisionSystem::clearFlightPath(origin, delta / distance, distance)) continue;

        best   = offset;
        target = enemy;
    }

    if(target) pilot.mTargetId = target->id();
    return target;
}

// -------------------------------------------------------------------
// 飛行操作の入力処理
// -------------------------------------------------------------------
CharacterCommand CharacterController::readFlightInput(float dt)
{
    auto& pilot      = *mPlayer->getCharacter();
    const auto delta = Input::getMouseDelta();
    const bool held  = !Input::isCursorMode() && Input::isMouseDown(Device::MouseButton::eRight);
    const bool steer = Input::isFlightMouseLocked() || held;
    const float rate = steer ? 0.0024f / (std::max)(dt, 0.001f) : 0.0f;

    Character::FlightInput input;
    input.stick.x      = static_cast<float>(Input::isKeyDown('D') - Input::isKeyDown('A'));
    input.stick.y      = static_cast<float>(Input::isKeyDown(VK_CONTROL) - Input::isKeyDown(VK_SPACE));
    input.mouse        = {delta.x * rate, delta.y * rate};
    input.accelerate   = Input::isKeyDown('W');
    input.brake        = Input::isKeyDown('S');
    input.boost        = Input::isKeyDown(VK_SHIFT);
    input.switchWeapon = Input::isKeyTrigger('F');

    if(!Input::isCursorMode()) CameraController::zoom(Input::getMouseWheelDelta());
    return pilot.steer(dt, input, held ? selectTarget(pilot, true) : nullptr);
}

// -------------------------------------------------------------------
// 敵機の索敵と追跡処理
// -------------------------------------------------------------------
CharacterCommand CharacterController::steerEnemy(Character& pilot, float dt, bool& firing)
{
    using State          = Character::FlightState;
    const auto& flight   = SceneBuilder::getFlightSettings();
    const auto& rotation = pilot.mModel.getRotation();
    const auto origin    = XMLoadFloat3(&pilot.mModel.getPosition()) + XMVectorSet(0, pilot.focusHeight() - pilot.mOriginHeight, 0, 0);
    XMVECTOR offset      = XMVectorZero();

    if(mPlayer && mPlayer->getCharacter()->isActive())
    {
        const auto& player = *mPlayer->getCharacter();
        offset             = XMLoadFloat3(&mPlayer->getPosition()) + XMVectorSet(0, player.focusHeight() - player.mOriginHeight, 0, 0) - origin;
    }

    const float distance = XMVectorGetX(XMVector3Length(offset));
    bool visible         = distance > 0.001f && distance <= flight.detectionRange;

    if(visible) visible = CollisionSystem::clearFlightPath(origin, offset / distance, distance);

    // すれ違って機首の後ろに回られたら、次の攻撃まで追跡し直す
    const auto forward = XMMatrixRotationRollPitchYaw(rotation.x, pilot.facing(), 0).r[2];
    const bool ahead   = XMVectorGetX(XMVector3Dot(forward, offset)) > 0.0f;

    if(!visible)
    {
        pilot.mFlightState = State::Search;
        pilot.mPursuitTime = 0.0f;
    }

    else if(!ahead || pilot.mFlightState == State::Search)
    {
        pilot.mFlightState = State::Pursue;
        pilot.mPursuitTime = 0.0f;
    }

    else if(pilot.mFlightState == State::Pursue)
    {
        pilot.mPursuitTime += dt;
        if(pilot.mPursuitTime >= 2.5f) pilot.mFlightState = State::Attack;
    }

    // 索敵中は緩やかに旋回し、発見後は旋回速度を制限して追う
    float turn         = 0.24f;
    float desiredPitch = 0.0f;
    float speed        = flight.enemyCruiseSpeed;

    if(pilot.mFlightState != State::Search)
    {
        // 着弾までの移動量を見込んで機首を向ける
        if(flight.enabled)
        {
            const auto velocity = XMLoadFloat3(&mPlayer->getCharacter()->mFlightVelocity);
            const float along   = XMVectorGetX(XMVector3Dot(offset, velocity));
            const float diff    = flight.laserSpeed * flight.laserSpeed - XMVectorGetX(XMVector3LengthSq(velocity));
            if(diff > 0.0f)
            {
                const float time = (along + std::sqrt(along * along + diff * distance * distance)) / diff;
                offset += velocity * (std::min)(time, flight.laserLifetime);
            }
        }

        const float aimDistance = XMVectorGetX(XMVector3Length(offset));
        const float heading     = std::atan2(XMVectorGetX(offset), XMVectorGetZ(offset));
        const float error       = XMScalarModAngle(heading - pilot.facing());
        turn                    = std::clamp(error, -0.325f, 0.325f);
        desiredPitch            = -std::asin(std::clamp(XMVectorGetY(offset) / (std::max)(aimDistance, 0.001f), -0.999f, 0.999f));
        speed                   = std::clamp((distance - flight.pursuitDistance) * 0.45f, 0.0f, flight.enemyMaxSpeed);
        firing                  = pilot.mFlightState == State::Attack && distance <= flight.attackRange && std::abs(error) < 0.12f &&
            std::abs(desiredPitch - rotation.x) < 0.12f;
    }

    const float yaw   = pilot.facing() + turn * dt;
    const float pitch = rotation.x + std::clamp(desiredPitch - rotation.x, -0.36f * dt, 0.36f * dt);
    return {std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), false, false,
        -std::sin(pitch), speed / 8.0f, -0.36f * turn};
}

// -------------------------------------------------------------------
// 操作中のキャラクターを取得
// -------------------------------------------------------------------
const Character* CharacterController::player()
{
    return mPlayer ? mPlayer->getCharacter() : nullptr;
}

// -------------------------------------------------------------------
// プレイヤーの入力処理
// -------------------------------------------------------------------
CharacterCommand CharacterController::readInput(float dt)
{
    if(mPlayer->getCharacter()->mSettings.flight) return readFlightInput(dt);

    if(Input::isMouseDown(Device::MouseButton::eRight))
    {
        const auto delta = Input::getMouseDelta();
        mMoveYaw         = XMScalarModAngle(mMoveYaw + CameraController::rotate(delta.x, delta.y));
    }

    CameraController::zoom(Input::getMouseWheelDelta());

    // カメラの水平角を基準に入力方向を決め、斜め移動でも速度を一定にする
    const int x = Input::isKeyDown('D') - Input::isKeyDown('A');
    const int z = Input::isKeyDown('W') - Input::isKeyDown('S');

    // 自動回避中も押し続けている方向へ進み、入力変更時に視点と揃える
    if(x != mInputX || z != mInputZ)
    {
        mMoveYaw = CameraController::yaw();
        mInputX  = x;
        mInputZ  = z;
    }

    const float sine   = std::sin(mMoveYaw);
    const float cosine = std::cos(mMoveYaw);
    return {x * cosine + z * sine, z * cosine - x * sine,
        Input::isKeyDown(VK_SHIFT), Input::isKeyTrigger(VK_SPACE)};
}

// -------------------------------------------------------------------
// 操作対象に応じて入力または敵機の行動を取得
// -------------------------------------------------------------------
CharacterCommand CharacterController::command(Character& pilot, float dt, bool& attack)
{
    if(&pilot.mModel == mPlayer) return readInput(dt);
    if(pilot.isEnemy()) return steerEnemy(pilot, dt, attack);
    return {};
}

// -------------------------------------------------------------------
// 全キャラクターの移動後にカメラと自機の武器を更新
// -------------------------------------------------------------------
void CharacterController::update(bool firing)
{
    if(!mPlayer) return;
    if(mPlayer->getDeleteFlag() || mPlayer->getCharacter()->getDeleteFlag())
    {
        forget(mPlayer);
        return;
    }

    auto& pilot = *mPlayer->getCharacter();
    if(!mPlayer->getProcessFlag() || !pilot.getProcessFlag()) return;

    const float dt = Display::FrameController::getSimulationDeltaTime();
    CameraController::update(dt, pilot, Input::isMouseDown(Device::MouseButton::eRight));
    if(auto* camera = ObjectManager::getMainCamera()) camera->refreshTrackingView();

    // 描画と同じ視点で発射判定
    if(pilot.isFlightTarget())
    {
        const auto* target = pilot.usesMissiles() ? selectTarget(pilot, false) : nullptr;
        pilot.updateWeapons(dt, firing, Input::isKeyTrigger('Q'), target);
    }
}
