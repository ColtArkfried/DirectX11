#pragma once

#include "../Scene/BaseObject.h"
#include <optional>
#include <random>
#include <vector>

namespace Ark::Scene
{
    class Model;
    class Character;
}

namespace Ark::Display
{
    enum class ProjectileSide { None, Player, Enemy };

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
        ProjectileSide side     = ProjectileSide::None;
        const Scene::Character* target = nullptr; // 誘導弾の追尾対象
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

        // 対象の登録と更新
        static void track(Scene::Model* model);
        static void forgetTarget(const Scene::Character* pilot);
        static void forget(Scene::Model* model);
        static void update(void);
        static void draw(const Scene::RenderContext& rc);
        static void cleanup(void);

        // 武器とエフェクト
        static bool launchMissile(FXMVECTOR origin, FXMVECTOR forward, const Scene::Character& target);
        static void deployFlares(FXMVECTOR origin, FXMMATRIX axes);
        static bool incomingMissile(const Scene::Character& target);
        static bool launchLaser(FXMVECTOR origin, FXMVECTOR forward, ProjectileSide side);
        static void emit(EffectEvent event, const XMFLOAT3& position);

        // 描画用データの参照
        static const std::vector<ContactFlash>& getFlashes(void) { return mFlashes; }
        static const std::vector<Particle>& getParticles(void) { return mParticles; }

    private:

        EffectSystem(void) = delete;
        EffectSystem(const EffectSystem&) = delete;
        ~EffectSystem(void) = delete;
        EffectSystem& operator=(const EffectSystem&) = delete;

        static constexpr const wchar_t* SHADER_PATH = L"Shader/Effect.hlsl";

        static bool setupDrawing(void);
        static void releaseDrawingResources(void);

        static void emitBoost(const Scene::Model& model, float boost, float seconds);

        struct Entry
        {
            Scene::Model* model;
            bool started;
        };

        inline static std::vector<Entry> mEntries; // 描画順に依存しない登録順

        inline static std::vector<Particle> mParticles;   // 描画する粒子と弾
        inline static std::vector<ContactFlash> mFlashes; // 接触時の発光

        inline static float mDustCount = 0.0f; // 次のフレームに繰り越す粒子数
        inline static std::mt19937 mRandom;    // 粒子の生成に使う乱数

        inline static ComPtr<ID3D11VertexShader> mVS;
        inline static ComPtr<ID3D11PixelShader> mPS;
        inline static ComPtr<ID3D11InputLayout> mLayout;

        inline static ComPtr<ID3D11Buffer> mInstances;
        inline static ComPtr<ID3D11Buffer> mMatrices;

        inline static ComPtr<ID3D11BlendState> mBlend;
        inline static ComPtr<ID3D11DepthStencilState> mDepth;
    };
}
