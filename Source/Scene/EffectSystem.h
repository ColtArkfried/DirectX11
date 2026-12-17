#pragma once

#include "../Common.h"
#include <optional>
#include <random>
#include <set>
#include <vector>

namespace Ark::Scene
{
    class Model;

    enum class LaserSide { None, Player, Enemy };

    enum class EffectEvent
    {
        eSpawn,
        eContact,
        eLaserHit,
        ePlayerHit,
        eEnemyHit,
        eDestroy
    };

    struct EffectSettings
    {
        bool spawn   = false;
        bool contact = false;
        bool destroy = false;
        float radius = 0.0f; // ワールド座標での判定半径。0 は判定対象外
    };

    struct Particle
    {
        XMFLOAT3 position;
        XMFLOAT3 velocity;
        XMFLOAT3 color;
        float size;
        float trailTime = 0.0f; // 光跡を描く秒数
        float age;
        float lifetime;
        float gravity;
        LaserSide laser = LaserSide::None; // 空間を直進して接触時に消える光弾
        int bouncesLeft = 0; // 残りの反発回数
    };

    struct ContactFlash
    {
        XMFLOAT3 position;
        float strength = 1.0f;
    };

    class EffectSystem
    {
    public:

        static constexpr size_t MAX_PARTICLES = 4096;

        const std::vector<ContactFlash>& getFlashes() const { return mFlashes; }
        void track(Model* model);
        void forget(Model* model);
        void update(float seconds);
        void setLaserHalfExtents(std::optional<XMFLOAT3> limits) { mLaserHalfExtents = limits; }
        bool launchLaser(FXMVECTOR origin, FXMVECTOR forward, LaserSide side);
        void emit(EffectEvent event, const XMFLOAT3& position);
        const std::vector<Particle>& getParticles() const { return mParticles; }

    private:

        struct Entry
        {
            Model* model;
            bool started;
        };

        using Contact = std::pair<Model*, Model*>;

        std::optional<XMFLOAT3> mLaserHalfExtents; // 原点から各軸の消滅境界までの距離
        std::vector<Entry> mEntries; // 描画のソートに依存しない登録順
        std::set<Contact> mContacts;

        std::vector<Particle> mParticles;
        std::vector<ContactFlash> mFlashes;

        std::mt19937 mRandom;
    };
}
