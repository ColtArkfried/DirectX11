#include "../Scene.h"
#include "../Control.h"
#include "../Display.h"
#include "../Utility.h"
#include <algorithm>
#include <cmath>
#include <functional>

// -------------------------------------------------------------------
// 配置に変更がなければ前回の階層をそのまま使う
// -------------------------------------------------------------------
void CollisionSystem::collectObstacles(CollisionSystem::Targets* targets, bool bounce)
{
    size_t count = 0;
    bool changed = mObstacleTree.nodes.empty();

    for(const auto* model : ObjectManager::getModels())
    {
        if(!model->getProcessFlag() || model->getDeleteFlag()) continue;
        const auto* pilot = model->getCharacter();
        if(pilot)
        {
            if(targets && pilot->isActive() && pilot->isFlightTarget()) targets->pilots.push_back(pilot);
            if(!bounce) continue;
        }

        // 同じ直方体なら型の判定と半径の再計算を省く
        const auto& center = model->getPosition();
        const auto& scale  = model->getScale();
        if(!pilot && count < mObstacles.size() && mObstacles[count].cube == model)
        {
            const auto& old = mObstacles[count];
            if(XMVector3Equal(XMLoadFloat3(&old.center), XMLoadFloat3(&center)) &&
               XMVector3Equal(XMLoadFloat3(&old.scale), XMLoadFloat3(&scale)))
            {
                ++count;
                continue;
            }
        }

        const auto* part = dynamic_cast<const PrimitiveModel*>(model);
        if(!part) continue;
        if(bounce && part->isFloor()) targets->floors.push_back(part);
        if(pilot || !part->isCube()) continue;

        const float radius = 0.5f * std::sqrt(scale.x * scale.x + scale.y * scale.y + scale.z * scale.z);
        if(count == mObstacles.size()) mObstacles.emplace_back();
        mObstacles[count++] = {part, center, scale, radius};
        changed = true;
    }

    if(!changed && count == mObstacles.size()) return;
    mObstacles.resize(count);
    clearTree(mObstacleTree);

    // 回転だけなら外接球の範囲は変わらない
    constexpr size_t LEAF_SIZE = 8;
    append<Split::Median>(mObstacleTree, 0, count, LEAF_SIZE, [](size_t i, XMVECTOR& low, XMVECTOR& high)
    {
        const auto center = XMLoadFloat3(&mObstacles[i].center);
        const auto radius = XMVectorReplicate(mObstacles[i].radius);
        low  = XMVectorMin(low, center - radius);
        high = XMVectorMax(high, center + radius);
    }, [](size_t i, auto axis)
    {
        return mObstacles[i].center.*axis;
    });
}

// -------------------------------------------------------------------
// 遮蔽物の確認は一つ見つけた時点で終了し、弾は最短距離まで調べる
// -------------------------------------------------------------------
bool CollisionSystem::intersectObstacles(FXMVECTOR origin, FXMVECTOR direction, float& nearest, bool visibility)
{
    bool hit = false;
    const bool blocked = queryRay(mObstacleTree, origin, direction, nearest, [&](size_t i)
    {
        const auto& target = mObstacles[i];
        if(!withinRadius(origin, XMLoadFloat3(&target.center), target.radius + nearest)) return false;

        float distance;
        if(!intersectCube(*target.cube, origin, direction, distance)) return false;
        if(visibility) return distance < nearest;

        if(distance <= nearest)
        {
            nearest = (std::max)(distance, 0.0f);
            hit     = true;
        }
        return false;
    });

    return blocked || hit;
}

// -------------------------------------------------------------------
// 機体間に遮蔽物がないか確認
// -------------------------------------------------------------------
bool CollisionSystem::clearFlightPath(FXMVECTOR origin, FXMVECTOR direction, float distance)
{
    collectObstacles(nullptr, false);
    return !intersectObstacles(origin, direction, distance, true);
}

// -------------------------------------------------------------------
// 弾と火花がある時だけ判定対象を集める
// -------------------------------------------------------------------
CollisionSystem::Targets CollisionSystem::collectTargets(const std::vector<Particle>& particles)
{
    Targets targets;
    const bool hasProjectile = std::any_of(particles.begin(), particles.end(),
        [](const Particle& p) { return p.side != ProjectileSide::None; });
    const bool hasBounce     = std::any_of(particles.begin(), particles.end(),
        [](const Particle& p) { return p.bouncesLeft > 0; });

    if(hasProjectile)
    {
        collectObstacles(&targets, hasBounce);
    }
    else if(hasBounce)
    {
        for(const auto* model : ObjectManager::getModels())
        {
            if(!model->getProcessFlag() || model->getDeleteFlag()) continue;
            const auto* part = dynamic_cast<const PrimitiveModel*>(model);
            if(part && part->isFloor()) targets.floors.push_back(part);
        }
    }

    return targets;
}

// -------------------------------------------------------------------
// 移動区間で最も近い命中位置を求め、火花は床で反発させる
// -------------------------------------------------------------------
std::optional<CollisionSystem::Impact> CollisionSystem::resolve(const Targets& targets,
    Particle& p, const XMFLOAT3& previous, float travelTime)
{
    if(p.side != ProjectileSide::None)
    {
        const auto start     = XMLoadFloat3(&previous);
        const auto velocity  = XMLoadFloat3(&p.velocity);
        const float speed    = XMVectorGetX(XMVector3Length(velocity));
        if(speed <= 0.0f) return std::nullopt;

        const auto direction = velocity / speed;
        float nearest        = speed * travelTime;
        bool hit             = false;
        EffectEvent event    = EffectEvent::eLaserHit;

        for(const auto* pilot : targets.pilots)
        {
            if(pilot->isEnemy() == (p.side == ProjectileSide::Enemy)) continue;

            float distance;
            if(intersectFlightBody(*pilot, start, direction, distance) && distance <= nearest)
            {
                event   = pilot->isEnemy() ? EffectEvent::eEnemyHit : EffectEvent::ePlayerHit;
                nearest = (std::max)(distance, 0.0f);
                hit     = true;
            }
        }

        if(intersectObstacles(start, direction, nearest, false))
        {
            event = EffectEvent::eLaserHit;
            hit   = true;
        }

        if(hit)
        {
            Impact impact = {event, {}};
            XMStoreFloat3(&impact.point, start + direction * nearest);
            return impact;
        }
    }

    if(p.bouncesLeft > 0)
    {
        for(const auto* floor : targets.floors)
        {
            const int before = p.bouncesLeft;
            bounceSpark(*floor, p, previous);
            if(p.bouncesLeft != before) break;
        }
    }

    return std::nullopt;
}

// -------------------------------------------------------------------
// 接触し始めたモデルの組だけにエフェクトを発生
// -------------------------------------------------------------------
void CollisionSystem::update(void)
{
    std::set<Contact> current;
    std::vector<const Model*> colliders;

    for(const Model* model : ObjectManager::getModels())
    {
        const auto& settings = model->getEffects();
        if(!model->getProcessFlag() || model->getDeleteFlag() || settings.radius <= 0.0f) continue;

        // 同じ組を二度調べないように、先に調べたモデルだけと比較する
        for(const Model* other : colliders)
        {
            const auto& target = other->getEffects();
            if(!settings.contact && !target.contact) continue;

            XMFLOAT3 point;
            if(!sphereContact(other->getPosition(), target.radius,
                model->getPosition(), settings.radius, point)) continue;

            // モデル削除で配列の順序が入れ替わっても同じ組として扱う
            const Contact pair = std::minmax(other, model, std::less<const Model*>{});
            current.insert(pair);
            if(!mContacts.contains(pair)) EffectSystem::emit(EffectEvent::eContact, point);
        }

        colliders.push_back(model);
    }

    mContacts.swap(current);
}

// -------------------------------------------------------------------
// 破棄されるモデルの接触履歴を削除
// -------------------------------------------------------------------
void CollisionSystem::forget(const Model* model)
{
    // 破棄された直方体のアドレスを次の生成に持ち越さない
    if(std::any_of(mObstacles.begin(), mObstacles.end(), [model](const Obstacle& item) { return item.cube == model; }))
    {
        mObstacles.clear();
        clearTree(mObstacleTree);
    }

    // プールで同じアドレスが再利用される前に接触履歴を消す
    std::erase_if(mContacts, [model](const Contact& pair)
    {
        return pair.first == model || pair.second == model;
    });
}

// -------------------------------------------------------------------
// シーン終了時に接触履歴を破棄
// -------------------------------------------------------------------
void CollisionSystem::cleanup(void)
{
    mObstacles.clear();
    clearTree(mObstacleTree);
    mContacts.clear();
    clearTerrain();
}

// -------------------------------------------------------------------
// 地形の判定データを破棄
// -------------------------------------------------------------------
void CollisionSystem::clearTerrain(void)
{
    std::vector<Triangle>().swap(mTriangles);
    mTerrainTree = {};
}

// -------------------------------------------------------------------
// 地形の当たり判定用データを登録
// -------------------------------------------------------------------
void CollisionSystem::addTerrain(Model& model, float streetHeight)
{
    const size_t first = mTriangles.size();
    model.update();
    const auto world = model.getWorldMatrix();

    for(const auto& mesh : *model.getMeshes())
    {
        BoundingBox bounds;
        mesh.bounds.Transform(bounds, world);
        const bool narrowDecoration = !model.isCameraIgnored() &&
            (std::max)(bounds.Extents.x * 2.0f, bounds.Extents.z * 2.0f) <= 0.8f;
        const bool cameraIgnore     = model.isCameraIgnored() || narrowDecoration;
        if(bounds.Center.y - bounds.Extents.y > streetHeight + 10 ||
           bounds.Center.y + bounds.Extents.y < streetHeight - 6) continue;

        for(size_t i = 0; i + 2 < mesh.indices.size(); i += 3)
        {
            const auto vertex = [&](size_t offset)
            {
                XMFLOAT3 p;
                XMStoreFloat3(&p, XMVector3TransformCoord(XMLoadFloat3(&mesh.positions[mesh.indices[i + offset]]), world));
                return p;
            };
            const auto a = vertex(0);
            const auto b = vertex(1);
            const auto c = vertex(2);
            if((std::min)({a.y, b.y, c.y}) > streetHeight + 10 ||
               (std::max)({a.y, b.y, c.y}) < streetHeight - 6) continue;

            auto normal = XMVector3Cross(XMLoadFloat3(&b) - XMLoadFloat3(&a), XMLoadFloat3(&c) - XMLoadFloat3(&a));
            if(XMVectorGetX(XMVector3LengthSq(normal)) < 1.0e-12f) continue;

            mTriangles.push_back({a, b, c, std::abs(XMVectorGetY(XMVector3Normalize(normal))) >= 0.7f,
                model.isCameraIgnored(), cameraIgnore});
        }
    }

    // 追加した地形だけを分割する
    constexpr size_t LEAF_SIZE = 12;
    append<Split::Midpoint>(mTerrainTree, first, mTriangles.size(), LEAF_SIZE, [](size_t i, XMVECTOR& low, XMVECTOR& high)
    {
        const auto& triangle = mTriangles[i];
        const auto a         = XMLoadFloat3(&triangle.a);
        const auto b         = XMLoadFloat3(&triangle.b);
        const auto c         = XMLoadFloat3(&triangle.c);

        low  = XMVectorMin(low, XMVectorMin(a, XMVectorMin(b, c)));
        high = XMVectorMax(high, XMVectorMax(a, XMVectorMax(b, c)));
    }, [](size_t i, auto axis)
    {
        const auto& t = mTriangles[i];
        return (t.a.*axis + t.b.*axis + t.c.*axis) / 3.0f;
    });
}

// -------------------------------------------------------------------
// 最初に交差する三角形までの距離を取得
// -------------------------------------------------------------------
float CollisionSystem::nearestHit(FXMVECTOR origin, FXMVECTOR direction, float limit, bool groundOnly, bool camera)
{
    queryRay(mTerrainTree, origin, direction, limit, [&](size_t i)
    {
        const auto& t = mTriangles[i];
        if(camera && t.cameraSweepIgnore) return false;
        if(groundOnly && !t.walkable) return false;

        float hit;
        if(rayHitTriangle(origin, direction, t.a, t.b, t.c, hit))
        {
            limit = (std::min)(limit, hit);
        }
        return false;
    });

    return limit;
}

// -------------------------------------------------------------------
// 足元の地面の高さを取得
// -------------------------------------------------------------------
float CollisionSystem::groundAt(const XMFLOAT3& position, float step)
{
    const auto origin  = XMLoadFloat3(&position) + g_XMIdentityR1 * step;
    const float height = position.y + step;
    return height - nearestHit(origin, -g_XMIdentityR1, height + 1000.0f, true);
}

namespace
{
    constexpr float RADIUS = 0.26f;
    constexpr float HEIGHT = 1.75f;
    constexpr float SKIN   = 0.001f; // 接触後の丸め誤差で壁に埋まるのを防ぐ
    constexpr float TOP    = HEIGHT - RADIUS;
    constexpr float BOTTOM = CollisionSystem::STEP_HEIGHT + RADIUS;

    // -------------------------------------------------------------------
    // ベクトルの内積を計算
    // -------------------------------------------------------------------
    float dot(FXMVECTOR a, FXMVECTOR b)
    {
        return XMVectorGetX(XMVector3Dot(a, b));
    }

    // -------------------------------------------------------------------
    // 縦の軸線と三角形の最短ベクトルを三角形側から軸側へ求める
    // -------------------------------------------------------------------
    XMVECTOR separation(FXMVECTOR low, FXMVECTOR high, const XMVECTOR (&vertices)[3])
    {
        const XMVECTOR face      = XMVector3Normalize(XMVector3Cross(vertices[1] - vertices[0], vertices[2] - vertices[0]));
        const float d0           = dot(low - vertices[0], face);
        const float d1           = dot(high - vertices[0], face);
        float t                  = d0 == d1 ? 0 : std::clamp(d0 / (d0 - d1), 0.0f, 1.0f);
        const XMVECTOR axisPoint = XMVectorLerp(low, high, t);

        // 面への垂線の足が三角形の中にある場合は面との距離が最短
        bool inside = true;

        for(int i = 0; i < 3; ++i)
        {
            const auto edge = vertices[(i + 1) % 3] - vertices[i];
            if(dot(XMVector3Cross(edge, axisPoint - vertices[i]), face) < 0)
            {
                inside = false;
                break;
            }
        }

        if(inside) return face * dot(axisPoint - vertices[0], face);

        // 両端球の中心から各辺への射影と、水平面で最も近い辺上の点を比較する
        XMVECTOR best = low - vertices[0];
        float bestSq  = dot(best, best);

        for(int i = 0; i < 3; ++i)
        {
            const auto a         = vertices[i];
            const auto edge      = vertices[(i + 1) % 3] - a;
            const float lengthSq = dot(edge, edge);
            const auto consider  = [&](float u)
            {
                const auto point = a + edge * std::clamp(u, 0.0f, 1.0f);
                const auto delta = XMVectorClamp(point, low, high) - point;
                float distanceSq = dot(delta, delta);

                if(distanceSq < bestSq)
                {
                    best   = delta;
                    bestSq = distanceSq;
                }
            };
            consider(dot(low - a, edge) / lengthSq);
            consider(dot(high - a, edge) / lengthSq);
            const auto horizontal    = XMVectorSetY(edge, 0);
            const float horizontalSq = dot(horizontal, horizontal);
            if(horizontalSq > 0) consider(dot(low - a, horizontal) / horizontalSq);
        }

        return best;
    }
}

// -------------------------------------------------------------------
// 移動区間全体を覆うボックスでBVHを絞り、最初に壁に接触する割合を求める
// -------------------------------------------------------------------
bool CollisionSystem::sweep(const XMFLOAT3& start, const XMFLOAT3& move, float& fraction, XMFLOAT3& normal, bool camera)
{
    const auto origin   = XMLoadFloat3(&start);
    const auto velocity = XMLoadFloat3(&move);

    // カメラは軸の長さがゼロの球として、上下移動も含めて判定する
    const bool stationary = move.x == 0 && move.y == 0 && move.z == 0;
    const float bottom    = camera ? 0.0f : BOTTOM;
    const float top       = camera ? 0.0f : TOP;
    const float radius    = (camera ? 0.14f : RADIUS) + SKIN;
    BoundingBox bounds({start.x + move.x * 0.5f, start.y + (bottom + top + move.y) * 0.5f, start.z + move.z * 0.5f},
        {std::abs(move.x) * 0.5f + radius, (top - bottom + std::abs(move.y)) * 0.5f + radius, std::abs(move.z) * 0.5f + radius});
    fraction = 1;

    const bool blocked = queryBox(mTerrainTree, bounds, [&](size_t j)
    {
        const auto& tri = mTriangles[j];
        if(camera && tri.cameraSweepIgnore) return false;

        // 接触用の余白で、ちょうど乗り越えられる高さの縁石に引っ掛からないようにする
        if(!camera && (tri.walkable || (std::max)({tri.a.y, tri.b.y, tri.c.y}) <= start.y + STEP_HEIGHT)) return false;

        const XMVECTOR vertices[] = {XMLoadFloat3(&tri.a), XMLoadFloat3(&tri.b), XMLoadFloat3(&tri.c)};
        if(!bounds.Intersects(vertices[0], vertices[1], vertices[2])) return false;

        // 分離面まで安全に進める距離だけ進み、辺や頂点で変化する法線を更新する
        float time = 0;

        for(int iteration = 0; iteration < 16 && time < fraction; ++iteration)
        {
            const auto point     = origin + velocity * time;
            const auto delta     = separation(point + g_XMIdentityR1 * bottom, point + g_XMIdentityR1 * top, vertices);
            const float distance = std::sqrt(dot(delta, delta));

            if(stationary)
            {
                if(distance < radius - SKIN) return true;
                break;
            }

            if(distance < 0.000001f) break;
            const auto n         = delta / distance;
            const float approach = -dot(velocity, n);
            if(approach <= 0.000001f) break;

            if(distance <= radius + 0.00001f || iteration == 15)
            {
                // キャラクターの高さは足場判定に任せ、カメラは上下の接触も扱う
                XMStoreFloat3(&normal, camera ? n : XMVector3Normalize(XMVectorSetY(n, 0)));
                fraction = time;
                break;
            }

            time += (distance - radius) / approach;
        }
        return false;
    });

    return blocked || fraction < 1;
}

// -------------------------------------------------------------------
// カメラの移動経路の衝突判定
// -------------------------------------------------------------------
bool CollisionSystem::cameraBlockedIgnoring(FXMVECTOR start, FXMVECTOR move, float& fraction)
{
    XMFLOAT3 origin, delta, normal;
    XMStoreFloat3(&origin, start);
    XMStoreFloat3(&delta, move);
    fraction = 1.0f;
    return sweep(origin, delta, fraction, normal, true);
}

// -------------------------------------------------------------------
// カメラを配置できるか判定
// -------------------------------------------------------------------
bool CollisionSystem::cameraPositionClear(FXMVECTOR position)
{
    XMFLOAT3 point, normal;
    XMStoreFloat3(&point, position);
    float fraction = 1.0f;
    return !sweep(point, {}, fraction, normal, true);
}

// -------------------------------------------------------------------
// キャラクターと地形の接触判定
// -------------------------------------------------------------------
bool CollisionSystem::blocked(const XMFLOAT3& position)
{
    float fraction;
    XMFLOAT3 normal;
    return sweep(position, {}, fraction, normal);
}

// -------------------------------------------------------------------
// 壁に沿ったキャラクターの移動
// -------------------------------------------------------------------
XMFLOAT3 CollisionSystem::slide(const XMFLOAT3& start, const XMFLOAT3& destination)
{
    return slideMove(start, {destination.x - start.x, 0, destination.z - start.z}, false);
}

// -------------------------------------------------------------------
// 壁に沿ったカメラの移動
// -------------------------------------------------------------------
XMFLOAT3 CollisionSystem::slideCamera(const XMFLOAT3& start, const XMFLOAT3& move)
{
    return slideMove(start, move, true);
}

// -------------------------------------------------------------------
// 注視点からカメラの球が通れる範囲に復帰位置を制限する
// -------------------------------------------------------------------
XMFLOAT3 CollisionSystem::cameraPosition(const XMFLOAT3& focus, const XMFLOAT3& move)
{
    float fraction;
    XMFLOAT3 normal;
    sweep(focus, move, fraction, normal, true);
    XMFLOAT3 eye;
    XMStoreFloat3(&eye, XMLoadFloat3(&focus) + XMLoadFloat3(&move) * fraction);

    return eye;
}

// -------------------------------------------------------------------
// 衝突後の移動方向と移動量の補正
// -------------------------------------------------------------------
XMFLOAT3 CollisionSystem::slideMove(const XMFLOAT3& start, XMFLOAT3 move, bool camera)
{
    XMFLOAT3 position = start;

    // 角で別の壁に当たる場合も残りの移動区間を再判定する
    for(int i = 0; i < 4; ++i)
    {
        if(move.x * move.x + move.y * move.y + move.z * move.z < 1.0e-10f) break;

        float fraction;
        XMFLOAT3 normal;
        const bool hit = sweep(position, move, fraction, normal, camera);
        position.x += move.x * fraction;
        position.y += move.y * fraction;
        position.z += move.z * fraction;
        if(!hit) break;

        // 壁に向かう移動成分を除いて壁沿いに進む
        const float inward = move.x * normal.x + move.y * normal.y + move.z * normal.z;
        move.x = (move.x - normal.x * inward) * (1 - fraction);
        move.y = (move.y - normal.y * inward) * (1 - fraction);
        move.z = (move.z - normal.z * inward) * (1 - fraction);
    }

    return position;
}

// -------------------------------------------------------------------
// カメラの衝突判定と接触面の法線取得
// -------------------------------------------------------------------
bool CollisionSystem::cameraBlocked(const XMFLOAT3& start, const XMFLOAT3& move, XMFLOAT3& normal)
{
    float fraction;
    return sweep(start, move, fraction, normal, true);
}

// -------------------------------------------------------------------
// 視点とキャラクターの左右端を通る平面で三角形を切り、見かけの幅を測る
// -------------------------------------------------------------------
float CollisionSystem::cameraCoverage(FXMVECTOR eye, FXMVECTOR focus, float halfWidth)
{
    constexpr float EPSILON = 0.0001f;
    const auto ray          = focus - eye;
    const auto flat         = XMVectorSetY(ray, 0);
    const float depth       = XMVectorGetX(XMVector3Length(flat));

    // 真上や同一点では水平回転の基準がないため、距離の制限だけに任せる
    if(depth <= EPSILON || halfWidth <= EPSILON) return 0.0f;

    const auto forward    = flat / depth;
    const auto right      = XMVector3Cross(g_XMIdentityR1, forward);
    const auto up         = XMVector3Normalize(XMVector3Cross(ray, right));
    const float halfAngle = std::atan2(halfWidth, depth);
    const auto side       = right * halfWidth;
    BoundingBox bounds;
    BoundingBox::CreateFromPoints(bounds, XMVectorMin(eye, focus - XMVectorAbs(side)),
        XMVectorMax(eye, focus + XMVectorAbs(side)));

    std::vector<std::pair<float, float>> intervals;
    queryBox(mTerrainTree, bounds, [&](size_t j)
    {
        const auto& tri = mTriangles[j];
        if(tri.cameraIgnore) return false;

        const XMVECTOR v[] = {XMLoadFloat3(&tri.a) - eye, XMLoadFloat3(&tri.b) - eye, XMLoadFloat3(&tri.c) - eye};
        const float h[]    = {dot(v[0], up), dot(v[1], up), dot(v[2], up)};
        XMVECTOR cut[2];
        int count = 0;

        for(int k = 0; k < 3; ++k)
        {
            const int n = (k + 1) % 3;
            if((h[k] < 0) == (h[n] < 0)) continue;

            cut[count++] = XMVectorLerp(v[k], v[n], h[k] / (h[k] - h[n]));
        }

        if(count != 2) return false;

        // 視点の後ろとキャラの奥を除き、正面基準の符号付き角度で±180度の境界を避ける
        float z0 = dot(cut[0], forward);
        float z1 = dot(cut[1], forward);

        if(z0 > z1)
        {
            std::swap(z0, z1);
            std::swap(cut[0], cut[1]);
        }

        if(z1 <= EPSILON || z0 >= depth) return false;
        const auto angle = [&](float z, int end)
        {
            const auto p = z == (end ? z1 : z0) ? cut[end] : XMVectorLerp(cut[0], cut[1], (z - z0) / (z1 - z0));
            return std::clamp(std::atan2(dot(p, right), z), -halfAngle, halfAngle);
        };
        const float a = angle((std::max)(z0, EPSILON), 0);
        const float b = angle((std::min)(z1, depth), 1);
        if(a != b) intervals.emplace_back((std::min)(a, b), (std::max)(a, b));
        return false;
    });

    // 手前と奥の遮蔽物で重なる部分を二重に数えない
    std::sort(intervals.begin(), intervals.end());
    float covered = 0;
    float end     = -halfAngle;

    // 重複を除いて遮蔽角を計算
    for(const auto& [left, rightEdge] : intervals)
    {
        covered += (std::max)(0.0f, rightEdge - (std::max)(left, end));
        end = (std::max)(end, rightEdge);
    }

    return std::clamp(covered / (2 * halfAngle), 0.0f, 1.0f);
}

// -------------------------------------------------------------------
// 肩幅と上下の範囲も遮られる場合だけ、視点を寄せて見通しを回復する
// -------------------------------------------------------------------
bool CollisionSystem::cameraOccluded(FXMVECTOR focus, FXMVECTOR back, float distance)
{
    const auto side   = XMVector3Normalize(XMVector3Cross(g_XMIdentityR1, back)) * RADIUS;
    const auto height = g_XMIdentityR1 * 0.65f;

    for(const auto& offset : {XMVectorZero(), side, -side, height, -height})
    {
        if(nearestHit(focus + offset, back, distance, false) >= distance) return false;
    }

    return true;
}

// -------------------------------------------------------------------
// 障害物までのカメラの移動距離を取得
// -------------------------------------------------------------------
float CollisionSystem::cameraDistance(FXMVECTOR focus, FXMVECTOR back, float distance)
{
    constexpr float CLEARANCE = 0.18f;
    float hit                 = nearestHit(focus, back, distance + CLEARANCE, false, true);
    return (std::max)(hit - CLEARANCE, 0.2f);
}

// -------------------------------------------------------------------
// 直方体とレイの交差判定
// -------------------------------------------------------------------
bool CollisionSystem::intersectCube(const PrimitiveModel& part, FXMVECTOR origin, FXMVECTOR direction, float& distance)
{
    if(!part.isCube()) return false;

    // ローカル空間に戻し、回転した薄い破片も線分で判定する
    XMFLOAT3 half;
    XMStoreFloat3(&half, XMVectorAbs(XMLoadFloat3(&part.mScale)) * 0.5f);
    return rayBox(origin, direction, XMLoadFloat3(&part.mPosition), half, part.mInverseRotation, distance);
}

// -------------------------------------------------------------------
// 指定位置に最も近い点を取得
// -------------------------------------------------------------------
XMVECTOR CollisionSystem::closestPoint(const PrimitiveModel& part, FXMVECTOR center)
{
    const XMVECTOR origin = XMLoadFloat3(&part.mPosition);
    const XMVECTOR offset = center - origin;
    XMVECTOR half         = XMVectorAbs(XMLoadFloat3(&part.mScale)) * 0.5f;

    if(part.mShape == L"sphere")
    {
        return origin + XMVector3ClampLength(offset, 0.0f, XMVectorGetX(half));
    }

    // 回転を戻して各辺の範囲に収める。床は厚さゼロの長方形として扱う
    if(part.mShape == L"floor") half = XMVectorSetY(half, 0.0f);
    if(!part.mHasRotation) return origin + XMVectorClamp(offset, -half, half);

    // ローカル座標で最近点を計算
    const XMVECTOR local = XMVector3TransformNormal(offset, part.mInverseRotation);
    return origin + XMVector3TransformNormal(XMVectorClamp(local, -half, half), part.mRotationMatrix);
}

// -------------------------------------------------------------------
// 床面を上から横切った位置が床の範囲内なら、法線方向と接線方向の速度を減衰させる
// -------------------------------------------------------------------
void CollisionSystem::bounceSpark(const PrimitiveModel& part, Particle& spark, const XMFLOAT3& previous)
{
    const XMVECTOR normal = part.mRotationMatrix.r[1];
    const XMVECTOR origin = XMLoadFloat3(&part.mPosition);
    const XMVECTOR start  = XMLoadFloat3(&previous);
    const XMVECTOR end    = XMLoadFloat3(&spark.position);

    XMVECTOR hit;
    float to;
    if(!crossPlane(start, end, origin, normal, hit, to)) return;
    if(!withinRadius(hit, closestPoint(part, hit), 0.001f)) return;

    const XMVECTOR velocity = XMLoadFloat3(&spark.velocity);
    const XMVECTOR vertical = XMVector3Dot(velocity, normal) * normal;
    XMStoreFloat3(&spark.velocity, (velocity - vertical) * 0.76f - vertical * 0.56f);
    XMStoreFloat3(&spark.position, hit - normal * (to * 0.56f));

    if(--spark.bouncesLeft == 0)
    {
        // 最後の小さな跳躍を終えるまでに消す
        spark.lifetime = (std::min)(spark.lifetime, spark.age + 1.8f * XMVectorGetX(
            XMVector3Dot(XMLoadFloat3(&spark.velocity), normal)) / spark.gravity);
    }
}

// -------------------------------------------------------------------
// 発射した球の移動先を求め、接触した場合は発光位置を返す
// -------------------------------------------------------------------
bool CollisionSystem::sweepSphere(const PrimitiveModel& sphere, float travel, float radius, XMFLOAT3& position)
{
    // 薄い床を通り抜けないよう、半径以下の間隔で移動経路を調べる
    const int steps      = (std::max)(1, static_cast<int>(std::ceil(travel / radius)));
    const XMVECTOR start = XMLoadFloat3(&sphere.mPosition);
    const XMVECTOR step  = XMLoadFloat3(&sphere.mDirection) * (travel / steps);

    for(int i = 1; i <= steps; ++i)
    {
        const XMVECTOR center = start + step * static_cast<float>(i);
        for(const Model* model : ObjectManager::getModels())
        {
            const auto* target = dynamic_cast<const PrimitiveModel*>(model);
            if(!target || target->mRemainingDistance > 0.0f ||
               target->getDeleteFlag() || !target->getProcessFlag()) continue;

            const XMVECTOR point = closestPoint(*target, center);
            if(!withinRadius(center, point, radius)) continue;

            // 壁の手前に発光の中心を置く
            XMStoreFloat3(&position, point + (center - point) * 2.0f);
            return true;
        }
    }

    XMStoreFloat3(&position, start + step * static_cast<float>(steps));
    return false;
}

// -------------------------------------------------------------------
// 機体とレイの交差判定
// -------------------------------------------------------------------
bool CollisionSystem::intersectFlightBody(const Character& pilot, FXMVECTOR start, FXMVECTOR direction, float& distance)
{
    // 機体のローカル座標で当たり判定
    const auto& rotation = pilot.mModel.getRotation();
    const auto inverse   = Utility::inverseRotation(XMMatrixRotationRollPitchYaw(rotation.x, rotation.y, rotation.z));
    const auto center    = XMLoadFloat3(&pilot.mModel.getPosition()) + XMVectorSet(0, pilot.mFocusHeight - pilot.mOriginHeight, 0, 0);
    const XMFLOAT3 half  = {pilot.mRadiusX, pilot.mFocusHeight, pilot.mRadiusZ};

    return rayBox(start, direction, center, half, inverse, distance);
}

// -------------------------------------------------------------------
// 床と直方体の上面の高さを求め、側面に重なった分を押し戻す
// -------------------------------------------------------------------
float CollisionSystem::resolveGround(const Character& pilot, XMFLOAT3& position, float oldY, float stepHeight, bool city)
{
    float ground = city ? CollisionSystem::groundAt({position.x, oldY, position.z}, pilot.mAirTime > 0 ? 0.01f : CollisionSystem::STEP_HEIGHT) : -1000.0f;

    // 補正した機体の向きに合わせ、水平面の判定幅と奥行きを求める
    float radiusX = pilot.mRadiusX;
    float radiusZ = pilot.mRadiusZ;

    if(pilot.mSettings.modelYaw != 0.0f)
    {
        const float yaw    = pilot.mFacing + pilot.mSettings.modelYaw;
        const float sine   = std::abs(std::sin(yaw));
        const float cosine = std::abs(std::cos(yaw));
        radiusX = cosine * pilot.mRadiusX + sine * pilot.mRadiusZ;
        radiusZ = sine * pilot.mRadiusX + cosine * pilot.mRadiusZ;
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
        else if(position.y + pilot.mHeight > bottom)
        {
            if(px < pz) position.x += std::copysign(px, dx);
            else position.z += std::copysign(pz, dz);
        }
    }

    return ground;
}
