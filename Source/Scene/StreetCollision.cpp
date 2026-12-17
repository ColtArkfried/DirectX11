#include "../Scene.h"
#include <cmath>

// -------------------------------------------------------------------
// 地形の当たり判定用データを登録
// -------------------------------------------------------------------
void StreetCollision::add(Model& model, float streetHeight)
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

    if(first < mTriangles.size()) build(first, mTriangles.size());
}

// -------------------------------------------------------------------
// 長辺方向で三角形の重心を振り分ける。偏った分割が続かないようにする
// -------------------------------------------------------------------
void StreetCollision::build(size_t first, size_t end)
{
    constexpr size_t LEAF_SIZE = 12;
    const size_t index         = mNodes.size();
    XMVECTOR low               = XMLoadFloat3(&mTriangles[first].a);
    XMVECTOR high              = low;

    for(size_t i = first; i < end; ++i)
    {
        const auto& t = mTriangles[i];
        const auto a  = XMLoadFloat3(&t.a);
        const auto b  = XMLoadFloat3(&t.b);
        const auto c  = XMLoadFloat3(&t.c);
        low  = XMVectorMin(low, XMVectorMin(a, XMVectorMin(b, c)));
        high = XMVectorMax(high, XMVectorMax(a, XMVectorMax(b, c)));
    }

    BoundingBox box;
    BoundingBox::CreateFromPoints(box, low, high);

    // 丸めによる境界上の取りこぼしを防ぐ
    box.Extents.x += 0.0001f;
    box.Extents.y += 0.0001f;
    box.Extents.z += 0.0001f;
    const size_t count = end - first;
    mNodes.push_back({box, first, count, index + 1});
    if(count <= LEAF_SIZE) return;

    // 最も長い軸に沿って三角形の重心を振り分ける
    auto axis = &XMFLOAT3::x;
    if(box.Extents.y > box.Extents.*axis) axis = &XMFLOAT3::y;
    if(box.Extents.z > box.Extents.*axis) axis = &XMFLOAT3::z;
    float split   = box.Center.*axis * 3.0f;
    size_t middle = first;

    for(size_t i = first; i < end; ++i)
    {
        const auto& t = mTriangles[i];
        if(t.a.*axis + t.b.*axis + t.c.*axis < split)
        {
            if(i != middle) std::swap(mTriangles[i], mTriangles[middle]);
            ++middle;
        }
    }

    // 分割が片側に偏りすぎたら要素数で二分する
    if(middle - first <= count / 16 || end - middle <= count / 16) middle = first + count / 2;

    mNodes[index].count = 0;
    build(first, middle);
    build(middle, end);
    mNodes[index].next = mNodes.size();
}

// -------------------------------------------------------------------
// 最初に交差する三角形までの距離を取得
// -------------------------------------------------------------------
float StreetCollision::nearestHit(FXMVECTOR origin, FXMVECTOR direction, float limit, bool groundOnly, bool camera) const
{
    for(size_t i = 0; i < mNodes.size();)
    {
        const auto& node = mNodes[i];
        float hit;

        if(!node.bounds.Intersects(origin, direction, hit) || hit > limit)
        {
            i = node.next;
            continue;
        }

        ++i;
        for(size_t j = node.first; j < node.first + node.count; ++j)
        {
            const auto& t = mTriangles[j];
            if(camera && t.cameraSweepIgnore) continue;
            if(groundOnly && !t.walkable) continue;
            if(TriangleTests::Intersects(origin, direction, XMLoadFloat3(&t.a), XMLoadFloat3(&t.b), XMLoadFloat3(&t.c), hit))
                limit = (std::min)(limit, hit);
        }
    }

    return limit;
}

// -------------------------------------------------------------------
// 足元の地面の高さを取得
// -------------------------------------------------------------------
float StreetCollision::groundAt(const XMFLOAT3& position, float step) const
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
    constexpr float BOTTOM = StreetCollision::STEP_HEIGHT + RADIUS;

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
bool StreetCollision::sweep(const XMFLOAT3& start, const XMFLOAT3& move, float& fraction, XMFLOAT3& normal, bool camera) const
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

    for(size_t i = 0; i < mNodes.size();)
    {
        const auto& node = mNodes[i];
        if(!bounds.Intersects(node.bounds))
        {
            i = node.next;
            continue;
        }

        ++i;
        for(size_t j = node.first; j < node.first + node.count; ++j)
        {
            const auto& tri = mTriangles[j];
            if(camera && tri.cameraSweepIgnore) continue;

            // 接触用の余白で、ちょうど乗り越えられる高さの縁石に引っ掛からないようにする
            if(!camera && (tri.walkable || (std::max)({tri.a.y, tri.b.y, tri.c.y}) <= start.y + STEP_HEIGHT)) continue;

            const XMVECTOR vertices[] = {XMLoadFloat3(&tri.a), XMLoadFloat3(&tri.b), XMLoadFloat3(&tri.c)};
            if(!bounds.Intersects(vertices[0], vertices[1], vertices[2])) continue;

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
        }
    }

    return fraction < 1;
}

// -------------------------------------------------------------------
// カメラの移動経路の衝突判定
// -------------------------------------------------------------------
bool StreetCollision::cameraBlockedIgnoring(FXMVECTOR start, FXMVECTOR move, float& fraction) const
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
bool StreetCollision::cameraPositionClear(FXMVECTOR position) const
{
    XMFLOAT3 point, normal;
    XMStoreFloat3(&point, position);
    float fraction = 1.0f;
    return !sweep(point, {}, fraction, normal, true);
}

// -------------------------------------------------------------------
// キャラクターと地形の接触判定
// -------------------------------------------------------------------
bool StreetCollision::blocked(const XMFLOAT3& position) const
{
    float fraction;
    XMFLOAT3 normal;
    return sweep(position, {}, fraction, normal);
}

// -------------------------------------------------------------------
// 壁に沿ったキャラクターの移動
// -------------------------------------------------------------------
XMFLOAT3 StreetCollision::slide(const XMFLOAT3& start, const XMFLOAT3& destination) const
{
    return slideMove(start, {destination.x - start.x, 0, destination.z - start.z}, false);
}

// -------------------------------------------------------------------
// 壁に沿ったカメラの移動
// -------------------------------------------------------------------
XMFLOAT3 StreetCollision::slideCamera(const XMFLOAT3& start, const XMFLOAT3& move) const
{
    return slideMove(start, move, true);
}

// -------------------------------------------------------------------
// 注視点からカメラの球が通れる範囲に復帰位置を制限する
// -------------------------------------------------------------------
XMFLOAT3 StreetCollision::cameraPosition(const XMFLOAT3& focus, const XMFLOAT3& move) const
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
XMFLOAT3 StreetCollision::slideMove(const XMFLOAT3& start, XMFLOAT3 move, bool camera) const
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
bool StreetCollision::cameraBlocked(const XMFLOAT3& start, const XMFLOAT3& move, XMFLOAT3& normal) const
{
    float fraction;
    return sweep(start, move, fraction, normal, true);
}

// -------------------------------------------------------------------
// 視点とキャラクターの左右端を通る平面で三角形を切り、見かけの幅を測る
// -------------------------------------------------------------------
float StreetCollision::cameraCoverage(FXMVECTOR eye, FXMVECTOR focus, float halfWidth) const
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
    for(size_t i = 0; i < mNodes.size();)
    {
        const auto& node = mNodes[i];
        if(!bounds.Intersects(node.bounds))
        {
            i = node.next;
            continue;
        }

        ++i;
        for(size_t j = node.first; j < node.first + node.count; ++j)
        {
            const auto& tri = mTriangles[j];
            if(tri.cameraIgnore) continue;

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

            if(count != 2) continue;

            // 視点の後ろとキャラの奥を除き、正面基準の符号付き角度で±180度の境界を避ける
            float z0 = dot(cut[0], forward);
            float z1 = dot(cut[1], forward);

            if(z0 > z1)
            {
                std::swap(z0, z1);
                std::swap(cut[0], cut[1]);
            }

            if(z1 <= EPSILON || z0 >= depth) continue;
            const auto angle = [&](float z, int end)
            {
                const auto p = z == (end ? z1 : z0) ? cut[end] : XMVectorLerp(cut[0], cut[1], (z - z0) / (z1 - z0));
                return std::clamp(std::atan2(dot(p, right), z), -halfAngle, halfAngle);
            };
            const float a = angle((std::max)(z0, EPSILON), 0);
            const float b = angle((std::min)(z1, depth), 1);
            if(a != b) intervals.emplace_back((std::min)(a, b), (std::max)(a, b));
        }
    }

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
bool StreetCollision::cameraOccluded(FXMVECTOR focus, FXMVECTOR back, float distance) const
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
float StreetCollision::cameraDistance(FXMVECTOR focus, FXMVECTOR back, float distance) const
{
    constexpr float CLEARANCE = 0.18f;
    float hit                 = nearestHit(focus, back, distance + CLEARANCE, false, true);
    return (std::max)(hit - CLEARANCE, 0.2f);
}
