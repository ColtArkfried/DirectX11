#include "EffectSystem.h"
#include "PrimitiveModel.h"
#include <algorithm>
#include "../Utility/SinCos.h"

using namespace Ark::Scene;

void EffectSystem::track(Model* model)
{
    mEntries.push_back({model, false});
}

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

void EffectSystem::update(float seconds)
{
    for(auto& flash : mFlashes) flash.strength -= seconds / 0.45f;
    std::erase_if(mFlashes, [](const ContactFlash& flash)
    {
        return flash.strength <= 0.0f;
    });

    // 有効な床だけを集め、床がないシーンではそのまま落下させる
    std::vector<const PrimitiveModel*> floors;
    if(!mParticles.empty())
    {
        for(const auto& entry : mEntries)
        {
            const auto* model = dynamic_cast<const PrimitiveModel*>(entry.model);
            if(model && model->isFloor() && model->getProcessFlag() && !model->getDeleteFlag())
            {
                floors.push_back(model);
            }
        }
    }

    for(auto& p : mParticles)
    {
        const XMFLOAT3 previous = p.position;
        p.age += seconds;
        p.position.x += p.velocity.x * seconds;
        p.position.y += (p.velocity.y - 0.5f * p.gravity * seconds) * seconds;
        p.position.z += p.velocity.z * seconds;
        p.velocity.y -= p.gravity * seconds;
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

        for(Model* a : colliders)
        {
            if(!settings.contact && !a->getEffects().contact) continue;
            const float radius = a->getEffects().radius + settings.radius;
            XMVECTOR start = XMLoadFloat3(&a->getPosition());
            XMVECTOR delta = XMLoadFloat3(&b->getPosition()) - start;
            if(XMVectorGetX(XMVector3LengthSq(delta)) > radius * radius) continue;

            // 同じ組の接触中は重複発火させず、離れて再接触したら発火する
            Contact pair = {a, b};
            current.insert(pair);
            if(mContacts.contains(pair)) continue;
            XMFLOAT3 point;
            XMStoreFloat3(&point, start + delta * (a->getEffects().radius / radius));
            emit(EffectEvent::eContact, point);
        }
        colliders.push_back(b);
    }
    mContacts.swap(current);
}

void EffectSystem::emit(EffectEvent event, const XMFLOAT3& position)
{
    // 生成は上昇する青い光、接触は火花、破棄は広がる紫の光
    const bool spawn = event == EffectEvent::eSpawn;
    const bool contact = event == EffectEvent::eContact;
    const XMFLOAT3 color = spawn ? XMFLOAT3(0.12f, 0.75f, 1.0f) :
        contact ? XMFLOAT3(1.0f, 0.42f, 0.06f) : XMFLOAT3(0.76f, 0.27f, 1.0f);
    std::uniform_real_distribution<float> random(0.0f, 1.0f);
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
        float speed = (0.4f + random(mRandom)) * (spawn ? 0.35f : 1.65f);
        Particle p = {};
        p.position = position;
        if(spawn)
        {
            p.position.x += x * 0.45f;
            p.position.z += z * 0.45f;
        }
        p.velocity = {x * speed, (0.4f + random(mRandom)) * (contact ? 4.2f : 1.8f), z * speed};
        p.color = color;
        p.size = (0.6f + random(mRandom)) * (contact ? 0.013f : 0.085f);
        if(contact) p.trailTime = 0.022f + random(mRandom) * 0.018f;
        p.lifetime = contact ? 2.6f + random(mRandom) * 0.7f : 0.6f + random(mRandom) * 0.6f;
        p.bouncesLeft = contact ? 3 : 0;
        p.gravity = spawn ? 0.0f : contact ? 9.8f : 4.0f;
        mParticles.push_back(p);
    }
}
