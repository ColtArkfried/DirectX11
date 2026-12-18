#include "../Scene.h"
#include "../Control.h"
#include "../Utility.h"
#include "../Display.h"
#include "../Device.h"
#include <algorithm>
#include <cmath>

using Device::DirectXManager;

// -------------------------------------------------------------------
// 描画リソースを解放し、破棄エフェクトを出さずに追跡を解除
// -------------------------------------------------------------------
void EffectSystem::cleanup(void)
{
    releaseDrawingResources();

    mEntries.clear();
    mParticles.clear();
    mFlashes.clear();

    mDustCount = 0.0f;
    mRandom.seed();
}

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
// 誘導ミサイルの発射
// -------------------------------------------------------------------
bool EffectSystem::launchMissile(FXMVECTOR origin, FXMVECTOR forward, const Character& target)
{
    if(mParticles.size() >= MAX_PARTICLES) return false;

    const auto& settings = SceneBuilder::getFlightSettings();
    Particle missile = {};
    XMStoreFloat3(&missile.position, origin);
    XMStoreFloat3(&missile.velocity, forward * settings.missileSpeed);
    missile.target    = &target;
    missile.side      = target.isEnemy() ? ProjectileSide::Player : ProjectileSide::Enemy;
    missile.color     = target.isEnemy() ? XMFLOAT3(0.6f, 3.5f, 2.0f) : XMFLOAT3(7.0f, 1.3f, 0.15f);
    missile.size      = 0.14f;
    missile.trailTime = 0.065f;
    missile.lifetime  = 2.0f * settings.missileRange / settings.missileSpeed;
    mParticles.push_back(missile);
    return true;
}

// -------------------------------------------------------------------
// 追尾中のミサイルの確認
// -------------------------------------------------------------------
bool EffectSystem::incomingMissile(const Character& target)
{
    return std::any_of(mParticles.begin(), mParticles.end(),
        [&](const Particle& p) { return p.target == &target; });
}

// -------------------------------------------------------------------
// 左右の翼から後方にフレアを散布
// -------------------------------------------------------------------
void EffectSystem::deployFlares(FXMVECTOR origin, FXMMATRIX axes)
{
    for(int i = 0; i < 24 && mParticles.size() < MAX_PARTICLES; ++i)
    {
        const float side = i % 2 ? 1.0f : -1.0f;
        const float up   = (i / 2 - 5.5f) * 0.75f;
        Particle flare = {};
        XMStoreFloat3(&flare.position, origin + axes.r[0] * (side * 0.32f));
        XMStoreFloat3(&flare.velocity, axes.r[0] * (side * (5.0f + i % 5)) + axes.r[1] * up - axes.r[2] * 3.0f);
        flare.color     = {6.0f, 3.0f, 0.45f};
        flare.size      = 0.085f;
        flare.trailTime = 0.13f;
        flare.lifetime  = 1.4f;
        mParticles.push_back(flare);
    }
}

// -------------------------------------------------------------------
// ミサイルの向きを毎秒120度まで補正
// -------------------------------------------------------------------
static void guideMissile(Particle& missile, float dt)
{
    const auto delta = missile.target->flightCenter() - XMLoadFloat3(&missile.position);
    if(XMVectorGetX(XMVector3LengthSq(delta)) < 0.000001f) return;

    const auto velocity = XMLoadFloat3(&missile.velocity);
    const auto forward  = XMVector3Normalize(velocity);
    const auto desired  = XMVector3Normalize(delta);
    const float angle   = XMVectorGetX(XMVector3AngleBetweenNormals(forward, desired));
    const float limit   = XMConvertToRadians(120.0f) * dt;

    if(angle <= limit)
    {
        XMStoreFloat3(&missile.velocity, desired * XMVector3Length(velocity));
        return;
    }

    auto axis = XMVector3Cross(forward, desired);
    if(XMVectorGetX(XMVector3LengthSq(axis)) < 0.000001f) axis = XMVector3Orthogonal(forward);
    XMStoreFloat3(&missile.velocity, XMVector3Rotate(velocity, XMQuaternionRotationAxis(axis, limit)));
}

// -------------------------------------------------------------------
// レーザーの発射
// -------------------------------------------------------------------
bool EffectSystem::launchLaser(FXMVECTOR origin, FXMVECTOR forward, ProjectileSide side)
{
    const auto& settings = SceneBuilder::getFlightSettings();
    if(mParticles.size() >= MAX_PARTICLES) return false;

    Particle laser = {};
    XMStoreFloat3(&laser.position, origin);
    XMStoreFloat3(&laser.velocity, forward * settings.laserSpeed);
    laser.color     = side == ProjectileSide::Enemy ? XMFLOAT3(6.0f, 0.04f, 0.02f) : XMFLOAT3(0.06f, 1.45f, 6.0f);
    laser.size      = 0.052f;
    laser.trailTime = 0.04f;
    laser.lifetime  = settings.laserLifetime;

    // 光弾は等速直線運動なので、境界に達する時刻を発射時に一度だけ求める
    if(settings.laserHalfExtents)
    {
        const float limit = CollisionSystem::exitTime(laser.position, laser.velocity, *settings.laserHalfExtents);
        laser.lifetime = (std::min)(laser.lifetime, limit);
        if(laser.lifetime <= 0.0f) return false;
    }

    laser.side = side;
    mParticles.push_back(laser);
    return true;
}

// -------------------------------------------------------------------
// ブースト時の噴射光と機体前方の宇宙塵
// -------------------------------------------------------------------
void EffectSystem::emitBoost(const Model& model, float boost, float seconds)
{
    if(boost <= 0.01f || mParticles.size() >= MAX_PARTICLES) return;

    const auto& rotation = model.getRotation();
    const auto axes      = XMMatrixRotationRollPitchYaw(rotation.x, rotation.y, rotation.z);
    const auto origin    = XMLoadFloat3(&model.getPosition());
    const auto& scale    = model.getScale();

    // 後方の噴射光は機体の通過位置に残す
    Particle glow = {};
    XMStoreFloat3(&glow.position, origin - axes.r[2] * (std::abs(scale.z) * 0.5f + 0.04f));
    glow.color    = {0.08f, 1.6f, 4.0f};
    glow.size     = 0.14f * boost;
    glow.lifetime = 0.022f;
    mParticles.push_back(glow);

    // 空間に粒子を置き、機体が通過するときの速度を見せる
    std::uniform_real_distribution<float> spread(-1.0f, 1.0f);
    mDustCount += boost * seconds * 220.0f;
    const int count = static_cast<int>(mDustCount);
    mDustCount -= count;
    for(int i = 0; i < count && mParticles.size() < MAX_PARTICLES; ++i)
    {
        const float x = spread(mRandom) * 12.0f;
        const float y = spread(mRandom) * 7.0f;
        if(x * x + y * y < 1.0f) continue;

        Particle dust = {};
        XMStoreFloat3(&dust.position, origin + axes.r[0] * x + axes.r[1] * y + axes.r[2] * 15.0f);
        dust.color    = {0.35f, 0.65f, 0.95f};
        dust.size     = 0.014f;
        dust.lifetime = 0.45f;
        mParticles.push_back(dust);
    }
}

// -------------------------------------------------------------------
// 発光とパーティクルの更新
// -------------------------------------------------------------------
void EffectSystem::update(void)
{
    // 飛行中は機体と弾の移動時間を揃える
    const float seconds = SceneBuilder::getFlightSettings().enabled
        ? Display::FrameController::getSimulationDeltaTime()
        : Display::FrameController::getDeltaTime();

    for(auto& flash : mFlashes) flash.strength -= seconds / 0.45f;
    std::erase_if(mFlashes, [](const ContactFlash& flash)
    {
        return flash.strength <= 0.0f;
    });

    const auto targets = CollisionSystem::collectTargets(mParticles);
    std::vector<CollisionSystem::Impact> impacts;
    for(auto& p : mParticles)
    {
        const XMFLOAT3 previous = p.position;

        const float travelTime = (std::min)(seconds, p.lifetime - p.age);
        if(p.target)
        {
            if(std::find(targets.pilots.begin(), targets.pilots.end(), p.target) == targets.pilots.end())
            {
                p.age = p.lifetime;
                continue;
            }

            if(p.target->flareActive())
            {
                // 誘導を切り、機体の横へ逸れた光跡だけを残す
                p.target   = nullptr;
                p.side     = ProjectileSide::None;
                p.lifetime = p.age + 0.35f;
                p.velocity.x += 40.0f;
            }
            else
            {
                guideMissile(p, travelTime);
            }
        }

        p.age += seconds;
        p.position.x += p.velocity.x * seconds;
        p.position.y += (p.velocity.y - 0.5f * p.gravity * seconds) * seconds;
        p.position.z += p.velocity.z * seconds;
        p.velocity.y -= p.gravity * seconds;

        // 寿命が尽きるフレームでは残り時間だけを判定に使う
        if(p.side == ProjectileSide::None && p.bouncesLeft <= 0) continue;
        if(const auto hit = CollisionSystem::resolve(targets, p, previous, travelTime))
        {
            impacts.push_back(*hit);
            p.age = p.lifetime;
        }
    }

    std::erase_if(mParticles, [](const Particle& p)
    {
        return p.age >= p.lifetime;
    });

    // 走査中の配列を再確保しないよう、命中の光はまとめて生成する
    for(const auto& [event, point] : impacts) emit(event, point);

    for(auto& entry : mEntries)
    {
        Model* model = entry.model;
        if(!model->getProcessFlag() || model->getDeleteFlag()) continue;

        const auto& flight = SceneBuilder::getFlightSettings();
        const auto* pilot  = model->getCharacter();
        if(flight.enabled && pilot && pilot->isActive() && pilot->acceptsUser() && pilot->isFlightTarget())
        {
            emitBoost(*model, pilot->boostRatio(flight), seconds);
        }

        const auto& settings = model->getEffects();

        // 初期位置と設定が確定した最初の更新で一度だけ生成する
        if(!entry.started)
        {
            entry.started = true;
            if(settings.spawn) emit(EffectEvent::eSpawn, model->getPosition());
        }
    }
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

// -------------------------------------------------------------------
// 破棄するキャラクターを追尾しているミサイルを取り除く
// -------------------------------------------------------------------
void EffectSystem::forgetTarget(const Character* pilot)
{
    std::erase_if(mParticles, [pilot](const Particle& p) { return p.target == pilot; });
}

namespace
{
    struct Instance
    {
        XMFLOAT4 center;
        XMFLOAT4 color;
        XMFLOAT4 motion; // 速度と光跡の秒数
    };

    struct Matrices
    {
        XMFLOAT4X4 view;
        XMFLOAT4X4 projection;
    };
}

// -------------------------------------------------------------------
// パーティクル描画用のリソース作成
// -------------------------------------------------------------------
bool EffectSystem::setupDrawing(void)
{
    auto device = DirectXManager::getDevice();
    const D3D11_INPUT_ELEMENT_DESC layout[] =
    {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1}
    };
    if(!DirectXManager::createShader(SHADER_PATH, layout, _countof(layout),
        mVS.ReleaseAndGetAddressOf(), mPS.ReleaseAndGetAddressOf(), mLayout.ReleaseAndGetAddressOf())) return false;

    // パーティクル用の動的バッファ作成
    D3D11_BUFFER_DESC buffer = {};
    buffer.ByteWidth      = sizeof(Instance) * MAX_PARTICLES;
    buffer.Usage          = D3D11_USAGE_DYNAMIC;
    buffer.BindFlags      = D3D11_BIND_VERTEX_BUFFER;
    buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    if(FAILED(device->CreateBuffer(&buffer, nullptr, mInstances.ReleaseAndGetAddressOf()))) return false;

    // 不透明物の奥にある粒子は隠し、粒子自身は深度を書き込まない
    D3D11_DEPTH_STENCIL_DESC depth = {};
    depth.DepthEnable    = TRUE;
    depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    depth.DepthFunc      = D3D11_COMPARISON_LESS_EQUAL;
    if(FAILED(device->CreateDepthStencilState(&depth, mDepth.ReleaseAndGetAddressOf()))) return false;

    D3D11_BLEND_DESC blend = {};
    auto& target           = blend.RenderTarget[0];
    target.BlendEnable = TRUE;

    // 火花は明るい背景にも色を残し、アルファがゼロの光は加算する
    target.SrcBlend              = D3D11_BLEND_ONE;
    target.DestBlend             = D3D11_BLEND_INV_SRC_ALPHA;
    target.BlendOp               = target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    target.SrcBlendAlpha         = D3D11_BLEND_ZERO;
    target.DestBlendAlpha        = D3D11_BLEND_ONE;
    target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    if(FAILED(device->CreateBlendState(&blend, mBlend.ReleaseAndGetAddressOf()))) return false;

    return DirectXManager::createBuffer(nullptr, sizeof(Matrices), D3D11_BIND_CONSTANT_BUFFER,
        mMatrices.ReleaseAndGetAddressOf());
}

// -------------------------------------------------------------------
// パーティクルの一括描画
// -------------------------------------------------------------------
void EffectSystem::draw(const RenderContext& rc)
{
    if(mParticles.empty()) return;

    if(!mMatrices && !setupDrawing())
    {
        releaseDrawingResources();
        return;
    }

    auto* context                   = rc.pContext;
    D3D11_MAPPED_SUBRESOURCE mapped = {};
    if(FAILED(context->Map(mInstances.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;

    auto* instance   = static_cast<Instance*>(mapped.pData);
    const UINT count = static_cast<UINT>((std::min)(mParticles.size(), MAX_PARTICLES));

    // インスタンスデータの設定
    for(UINT i = 0; i < count; ++i)
    {
        const Particle& p = mParticles[i];
        float fade        = 1.0f - p.age / p.lifetime;
        instance[i].center = {p.position.x, p.position.y, p.position.z, p.size * (0.5f + fade)};
        instance[i].color  = {p.color.x, p.color.y, p.color.z, fade};
        instance[i].motion = {p.velocity.x, p.velocity.y, p.velocity.z, (std::min)(p.age, p.trailTime)};
    }

    context->Unmap(mInstances.Get(), 0);

    Matrices data;
    XMStoreFloat4x4(&data.view, XMMatrixTranspose(rc.viewMatrix));
    XMStoreFloat4x4(&data.projection, XMMatrixTranspose(rc.projectionMatrix));
    context->UpdateSubresource(mMatrices.Get(), 0, nullptr, &data, 0, 0);
    context->VSSetConstantBuffers(0, 1, mMatrices.GetAddressOf());
    context->VSSetShader(mVS.Get(), nullptr, 0);
    context->PSSetShader(mPS.Get(), nullptr, 0);
    context->IASetInputLayout(mLayout.Get());
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    const UINT stride = sizeof(Instance);
    const UINT offset = 0;
    context->IASetVertexBuffers(0, 1, mInstances.GetAddressOf(), &stride, &offset);

    // 全粒子を一括描画し、出力状態を戻す
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11DepthStencilState> depth;
    float factors[4];
    UINT mask, reference;
    context->OMGetBlendState(blend.GetAddressOf(), factors, &mask);
    context->OMGetDepthStencilState(depth.GetAddressOf(), &reference);

    context->OMSetDepthStencilState(mDepth.Get(), 0);
    context->OMSetBlendState(mBlend.Get(), nullptr, 0xffffffff);
    context->DrawInstanced(6, count, 0, 0);
    rc.triangles += 2 * count;

    // ブレンドと深度ステートの復元
    context->OMSetBlendState(blend.Get(), factors, mask);
    context->OMSetDepthStencilState(depth.Get(), reference);
}

// -------------------------------------------------------------------
// パーティクルの描画リソースを解放
// -------------------------------------------------------------------
void EffectSystem::releaseDrawingResources(void)
{
    mVS.Reset();
    mPS.Reset();
    mLayout.Reset();

    mInstances.Reset();
    mMatrices.Reset();

    mBlend.Reset();
    mDepth.Reset();
}
