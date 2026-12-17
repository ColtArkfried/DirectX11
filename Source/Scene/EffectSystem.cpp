#include "../Scene.h"
#include <algorithm>
#include <cfloat>
#include <cmath>
#include "../Utility.h"

// -------------------------------------------------------------------
// エフェクトの対象モデルを登録
// -------------------------------------------------------------------
void EffectSystem::track(Model* model)
{
    mEntries.push_back({model, false});
}

// -------------------------------------------------------------------
// 対象モデルの登録解除
// -------------------------------------------------------------------
void EffectSystem::forget(Model* model)
{
    // プールで同じアドレスが再利用される前に接触履歴を消す
    std::erase_if(mContacts, [model](const Contact& pair)
    {
        return pair.first == model || pair.second == model;
    });
    auto it = std::find_if(mEntries.begin(), mEntries.end(), [model](const Entry& entry)
    {
        return entry.model == model;
    });
    if(it == mEntries.end()) return;

    if(it->started && model->getEffects().destroy)
    {
        emit(EffectEvent::eDestroy, model->getPosition());
    }

    mEntries.erase(it);
}

// -------------------------------------------------------------------
// レーザーの発射
// -------------------------------------------------------------------
bool EffectSystem::launchLaser(FXMVECTOR origin, FXMVECTOR forward, LaserSide side)
{
    if(mParticles.size() >= MAX_PARTICLES) return false;

    Particle laser = {};
    XMStoreFloat3(&laser.position, origin);
    XMStoreFloat3(&laser.velocity, forward * 72.0f);
    laser.color     = side == LaserSide::Enemy ? XMFLOAT3(6.0f, 0.04f, 0.02f) : XMFLOAT3(0.06f, 1.45f, 6.0f);
    laser.size      = 0.052f;
    laser.trailTime = 0.04f;
    laser.lifetime  = 1.8f;

    // 光弾は等速直線運動なので、境界に達する時刻を発射時に一度だけ求める
    if(mLaserHalfExtents)
    {
        const auto exitTime = [](float position, float speed, float extent)
        {
            if(std::abs(position) > extent) return 0.0f;
            if(speed == 0.0f) return FLT_MAX;
            return (std::copysign(extent, speed) - position) / speed;
        };
        const auto& pos   = laser.position;
        const auto& vel   = laser.velocity;
        const auto& limit = *mLaserHalfExtents;
        laser.lifetime = (std::min)({laser.lifetime, exitTime(pos.x, vel.x, limit.x),
            exitTime(pos.y, vel.y, limit.y), exitTime(pos.z, vel.z, limit.z)});
        if(laser.lifetime <= 0.0f) return false;
    }

    laser.laser = side;
    mParticles.push_back(laser);
    return true;
}

// -------------------------------------------------------------------
// パーティクルの更新と接触判定
// -------------------------------------------------------------------
void EffectSystem::update(float seconds)
{
    for(auto& flash : mFlashes) flash.strength -= seconds / 0.45f;
    std::erase_if(mFlashes, [](const ContactFlash& flash)
    {
        return flash.strength <= 0.0f;
    });

    // 型の判定と外接球の計算を光弾ごとに繰り返さない
    struct CubeTarget
    {
        const PrimitiveModel* cube;
        XMFLOAT3 center;
        float radius;
    };
    std::vector<CubeTarget> cubes;
    std::vector<const Character*> pilots;
    std::vector<const PrimitiveModel*> floors;
    const bool hasLaser = std::any_of(mParticles.begin(), mParticles.end(),
        [](const Particle& p) { return p.laser != LaserSide::None; });

    const bool hasBounce = std::any_of(mParticles.begin(), mParticles.end(),
        [](const Particle& p) { return p.bouncesLeft > 0; });

    // 衝突判定が必要な粒子があるときだけ対象を集める
    if(hasLaser || hasBounce)
    {
        if(hasLaser) cubes.reserve(mEntries.size());
        for(const auto& entry : mEntries)
        {
            const auto* model = entry.model;
            if(!model->getProcessFlag() || model->getDeleteFlag()) continue;

            const auto* part = dynamic_cast<const PrimitiveModel*>(model);
            if(hasBounce && part && part->isFloor()) floors.push_back(part);
            if(!hasLaser) continue;

            if(const auto* pilot = model->getCharacter())
            {
                if(pilot->isFlightTarget()) pilots.push_back(pilot);
            }

            else if(part && part->isCube())
            {
                const auto& scale  = part->getScale();
                const float radius = 0.5f * std::sqrt(scale.x * scale.x + scale.y * scale.y + scale.z * scale.z);
                cubes.push_back({part, part->getPosition(), radius});
            }
        }
    }

    std::vector<std::pair<EffectEvent, XMFLOAT3>> impacts;
    for(auto& p : mParticles)
    {
        const XMFLOAT3 previous = p.position;

        // 最後のフレームは境界までの区間だけを判定する
        const float travelTime = (std::min)(seconds, p.lifetime - p.age);
        p.age += seconds;
        p.position.x += p.velocity.x * seconds;
        p.position.y += (p.velocity.y - 0.5f * p.gravity * seconds) * seconds;
        p.position.z += p.velocity.z * seconds;
        p.velocity.y -= p.gravity * seconds;

        if(p.laser != LaserSide::None)
        {
            const auto start     = XMLoadFloat3(&previous);
            const auto velocity  = XMLoadFloat3(&p.velocity);
            const auto direction = XMVector3Normalize(velocity);
            float nearest        = XMVectorGetX(XMVector3Length(velocity)) * travelTime;
            bool hit             = false;
            EffectEvent event    = EffectEvent::eLaserHit;

            for(const auto* pilot : pilots)
            {
                if(pilot->isEnemy() == (p.laser == LaserSide::Enemy)) continue;

                float distance;
                if(pilot->intersectFlightBody(start, direction, distance) && distance <= nearest)
                {
                    event   = pilot->isEnemy() ? EffectEvent::eEnemyHit : EffectEvent::ePlayerHit;
                    nearest = (std::max)(distance, 0.0f);
                    hit     = true;
                }
            }

            for(const auto& target : cubes)
            {
                // このフレームの移動距離を足しても届かない物体は詳細判定から外す
                const float dx    = target.center.x - previous.x;
                const float dy    = target.center.y - previous.y;
                const float dz    = target.center.z - previous.z;
                const float reach = target.radius + nearest;
                if(dx * dx + dy * dy + dz * dz > reach * reach) continue;

                float distance;
                if(target.cube->intersectCube(start, direction, distance) && distance <= nearest)
                {
                    event   = EffectEvent::eLaserHit;
                    nearest = (std::max)(distance, 0.0f);
                    hit     = true;
                }
            }

            if(hit)
            {
                XMStoreFloat3(&impacts.emplace_back(event, XMFLOAT3{}).second, start + direction * nearest);
                p.age = p.lifetime;
            }
        }

        if(p.bouncesLeft > 0)
        {
            for(const auto* floor : floors)
            {
                const int before = p.bouncesLeft;
                floor->bounceSpark(p, previous);
                if(p.bouncesLeft != before) break;
            }
        }
    }

    std::erase_if(mParticles, [](const Particle& p)
    {
        return p.age >= p.lifetime;
    });

    // 走査中の配列を再確保しないよう、命中の光はまとめて生成する
    for(const auto& [event, point] : impacts) emit(event, point);

    std::set<Contact> current;
    std::vector<Model*> colliders;

    for(auto& entry : mEntries)
    {
        Model* b = entry.model;
        if(!b->getProcessFlag() || b->getDeleteFlag()) continue;

        const auto& settings = b->getEffects();

        // 初期位置と設定が確定した最初の更新で一度だけ生成する
        if(!entry.started)
        {
            entry.started = true;
            if(settings.spawn) emit(EffectEvent::eSpawn, b->getPosition());
        }

        if(!(settings.radius > 0.0f)) continue;

        // 比較済みの組を避けるため、先に登録されたモデルだけを調べる
        for(Model* a : colliders)
        {
            if(!settings.contact && !a->getEffects().contact) continue;

            const float radius = a->getEffects().radius + settings.radius;
            XMVECTOR start     = XMLoadFloat3(&a->getPosition());
            XMVECTOR delta     = XMLoadFloat3(&b->getPosition()) - start;
            if(XMVectorGetX(XMVector3LengthSq(delta)) > radius * radius) continue;

            // 同じ組の接触中は重複発火させず、離れて再接触したら発火する
            Contact pair = {a, b};
            current.insert(pair);
            if(mContacts.contains(pair)) continue;

            // 半径の比から接触位置を計算
            XMFLOAT3 point;
            XMStoreFloat3(&point, start + delta * (a->getEffects().radius / radius));
            emit(EffectEvent::eContact, point);
        }

        colliders.push_back(b);
    }

    // 次のフレーム用に接触中の組を保存
    mContacts.swap(current);
}

// -------------------------------------------------------------------
// エフェクトの発生処理
// -------------------------------------------------------------------
void EffectSystem::emit(EffectEvent event, const XMFLOAT3& position)
{
    // 生成は上昇する青い光、接触は火花、破棄は広がる紫の光
    const bool spawn     = event == EffectEvent::eSpawn;
    const bool contact   = event == EffectEvent::eContact;
    const XMFLOAT3 color = spawn ? XMFLOAT3(0.12f, 0.75f, 1.0f) :
        contact ? XMFLOAT3(1.0f, 0.42f, 0.06f) : XMFLOAT3(0.76f, 0.27f, 1.0f);
    std::uniform_real_distribution<float> random(0.0f, 1.0f);

    if(event == EffectEvent::eLaserHit || event == EffectEvent::ePlayerHit || event == EffectEvent::eEnemyHit)
    {
        mFlashes.push_back({position});

        // 近距離での連続被弾でも操縦視界を遮らないようにする
        const bool bodyHit   = event != EffectEvent::eLaserHit;
        const int sparkCount = bodyHit ? 14 : 32;

        for(int i = 0; i < sparkCount && mParticles.size() < MAX_PARTICLES; ++i)
        {
            const float y      = 2.0f * random(mRandom) - 1.0f;
            const float radial = std::sqrt(1.0f - y * y);
            const float angle  = XM_2PI * random(mRandom);
            const float speed  = (bodyHit ? 0.55f : 1.0f) * (2.0f + 5.0f * random(mRandom));

            Particle spark = {};
            spark.position = position;
            spark.velocity = {speed * radial * std::cos(angle), speed * y, speed * radial * std::sin(angle)};
            spark.color    = i % 3 ? XMFLOAT3(2.6f, 0.65f, 0.1f) : XMFLOAT3(0.35f, 1.1f, 3.0f);
            if(event == EffectEvent::ePlayerHit) spark.color = {4.0f, 0.12f, 0.03f};
            spark.size      = event == EffectEvent::ePlayerHit ? 0.022f : 0.045f;
            spark.trailTime = 0.055f;
            spark.lifetime  = (bodyHit ? 0.5f : 1.0f) * (0.14f + 0.24f * random(mRandom));
            mParticles.push_back(spark);
        }

        return;
    }

    if(contact)
    {
        // 床面にも光が届くよう、点光源を少し持ち上げる
        mFlashes.push_back({{position.x, position.y + 0.35f, position.z}});
    }

    std::uniform_int_distribution<int> degrees(0, 359);
    const int count = contact ? 48 : 72;

    for(int i = 0; i < count && mParticles.size() < MAX_PARTICLES; ++i)
    {
        const auto [z, x] = Utility::sinCosDegrees(degrees(mRandom));
        float speed       = (0.4f + random(mRandom)) * (spawn ? 0.35f : 1.65f);
        Particle p        = {};
        p.position = position;

        if(spawn)
        {
            p.position.x += x * 0.45f;
            p.position.z += z * 0.45f;
        }

        p.velocity = {x * speed, (0.4f + random(mRandom)) * (contact ? 4.2f : 1.8f), z * speed};
        p.color    = color;
        p.size     = (0.6f + random(mRandom)) * (contact ? 0.013f : 0.085f);
        if(contact) p.trailTime = 0.022f + random(mRandom) * 0.018f;
        p.lifetime    = contact ? 2.6f + random(mRandom) * 0.7f : 0.6f + random(mRandom) * 0.6f;
        p.bouncesLeft = contact ? 3 : 0;
        p.gravity     = spawn ? 0.0f : contact ? 9.8f : 4.0f;
        mParticles.push_back(p);
    }
}
