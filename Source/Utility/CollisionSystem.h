#pragma once

#include "../Common.h"
#include <DirectXCollision.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <limits>
#include <numeric>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace Ark::Scene
{
    class Model;
    class PrimitiveModel;
    class Character;
}

namespace Ark::Display
{
    struct Particle;
    enum class EffectEvent;
}

namespace Ark::Utility
{

    // -------------------------------------------------------------------
    // シーン内の衝突判定と接触履歴の管理
    // -------------------------------------------------------------------
    class CollisionSystem
    {
    public:
        CollisionSystem(void) = delete;

        struct Targets
        {
            std::vector<const Scene::Character*> pilots;      // 機体
            std::vector<const Scene::PrimitiveModel*> floors; // 火花が反発する床
        };

        struct Impact
        {
            Display::EffectEvent event; // 命中した相手の種類
            XMFLOAT3 point;           // 命中位置
        };

        static bool clearFlightPath(FXMVECTOR origin, FXMVECTOR direction, float distance);
        static Targets collectTargets(const std::vector<Display::Particle>& particles);
        static std::optional<Impact> resolve(const Targets& targets, Display::Particle& particle,
            const XMFLOAT3& previous, float travelTime);

        static void update(void);
        static void forget(const Scene::Model* model);
        static void cleanup(void);

        // 地形とカメラの判定
        static bool sweepSphere(const Scene::PrimitiveModel& sphere, float travel, float radius, XMFLOAT3& position);
        static float resolveGround(const Scene::Character& pilot, XMFLOAT3& position, float oldY, float stepHeight, bool city);

        static void clearTerrain(void);
        static void addTerrain(Scene::Model& model, float streetHeight);
        static float groundAt(const XMFLOAT3& position, float step);
        static constexpr float STEP_HEIGHT = 0.27f; // 歩行時にまたげる段差
        static XMFLOAT3 slide(const XMFLOAT3& start, const XMFLOAT3& destination);
        static bool blocked(const XMFLOAT3& position);
        static XMFLOAT3 slideCamera(const XMFLOAT3& start, const XMFLOAT3& move);
        static XMFLOAT3 cameraPosition(const XMFLOAT3& focus, const XMFLOAT3& move);
        static bool cameraBlocked(const XMFLOAT3& start, const XMFLOAT3& move, XMFLOAT3& normal);
        static float cameraCoverage(FXMVECTOR eye, FXMVECTOR focus, float halfWidth);
        static bool cameraBlockedIgnoring(FXMVECTOR start, FXMVECTOR move, float& fraction);
        static bool cameraPositionClear(FXMVECTOR position);
        static bool cameraOccluded(FXMVECTOR focus, FXMVECTOR back, float distance);
        static float cameraDistance(FXMVECTOR focus, FXMVECTOR back, float distance);


        // -------------------------------------------------------------------
        // XY 平面上で点が直線上にあるか判定する。両端が同じ場合は点として扱う
        // -------------------------------------------------------------------
        static bool pointHitLine(const XMFLOAT3& point, const XMFLOAT3& a, const XMFLOAT3& b)
        {
            return lineSide({point.x, point.y}, {a.x, a.y}, {b.x, b.y}) == 0;
        }

        // -------------------------------------------------------------------
        // XZ 平面に投影した線分同士の交差判定。端点と同一直線上の重なりを含む
        // -------------------------------------------------------------------
        static bool lineHitLine(const XMFLOAT3& a, const XMFLOAT3& b, const XMFLOAT3& c, const XMFLOAT3& d)
        {
            const XMFLOAT2 p = {a.x, a.z};
            const XMFLOAT2 q = {b.x, b.z};
            const XMFLOAT2 r = {c.x, c.z};
            const XMFLOAT2 s = {d.x, d.z};

            const int first  = lineSide(r, p, q);
            const int second = lineSide(s, p, q);
            const int third  = lineSide(p, r, s);
            const int fourth = lineSide(q, r, s);

            if(first * second < 0 && third * fourth < 0) return true;

            // どちらの線分が長くても判定できるよう両方の端点を調べる
            return (first  == 0 && inBounds(r, p, q)) || (second == 0 && inBounds(s, p, q)) ||
                   (third  == 0 && inBounds(p, r, s)) || (fourth == 0 && inBounds(q, r, s));
        }

        // -------------------------------------------------------------------
        // 点が三角形の面上かつ内側にあるか判定する。辺と頂点を含む
        // -------------------------------------------------------------------
        static bool pointHitTriangle(const XMFLOAT3& point, const XMFLOAT3& a,
            const XMFLOAT3& b, const XMFLOAT3& c)
        {
            return lineHitTriangle(point, point, a, b, c);
        }

        // -------------------------------------------------------------------
        // 線分と三角形の交差判定。同一平面上では始点に最も近い交点を返す
        // -------------------------------------------------------------------
        static bool lineHitTriangle(const XMFLOAT3& start, const XMFLOAT3& end,
            const XMFLOAT3& a, const XMFLOAT3& b, const XMFLOAT3& c, XMFLOAT3* hit = nullptr)
        {
            const XMVECTOR vertices[] = {XMLoadFloat3(&a), XMLoadFloat3(&b), XMLoadFloat3(&c)};
            const auto normal         = XMVector3Normalize(XMVector3Cross(vertices[1] - vertices[0], vertices[2] - vertices[0]));
            if(XMVector3Equal(normal, XMVectorZero())) return false;

            const auto from = XMLoadFloat3(&start);
            const auto to   = XMLoadFloat3(&end);
            const float d0  = XMVectorGetX(XMVector3Dot(from - vertices[0], normal));
            const float d1  = XMVectorGetX(XMVector3Dot(to - vertices[0], normal));

            // 面を横切る場合は交点だけ、面上にある場合は線分全体を調べる
            float first = 0.0f;
            float last  = 1.0f;
            if(std::abs(d0) > HIT_EPSILON || std::abs(d1) > HIT_EPSILON)
            {
                if((d0 > HIT_EPSILON && d1 > HIT_EPSILON) || (d0 < -HIT_EPSILON && d1 < -HIT_EPSILON)) return false;
                first = std::clamp(d0 / (d0 - d1), 0.0f, 1.0f);
                last  = first;
            }

            // 各辺の内側に残る区間を求める
            for(int i = 0; i < 3; ++i)
            {
                const auto edge   = vertices[(i + 1) % 3] - vertices[i];
                const auto inward = XMVector3Normalize(XMVector3Cross(normal, edge));
                const float left  = XMVectorGetX(XMVector3Dot(XMVectorLerp(from, to, first) - vertices[i], inward));
                const float right = XMVectorGetX(XMVector3Dot(XMVectorLerp(from, to, last) - vertices[i], inward));

                if(left < -HIT_EPSILON && right < -HIT_EPSILON) return false;
                if(left >= -HIT_EPSILON && right >= -HIT_EPSILON) continue;

                const float t = first + (last - first) * std::clamp(left / (left - right), 0.0f, 1.0f);
                if(left < -HIT_EPSILON) first = t;
                else last = t;
            }

            if(hit) XMStoreFloat3(hit, XMVectorLerp(from, to, first));
            return true;
        }

        // -------------------------------------------------------------------
        // 頂点の並びで決まる法線と反対側に点があるか判定する
        // -------------------------------------------------------------------
        static bool isBehindTriangle(const XMFLOAT3& a, const XMFLOAT3& b,
            const XMFLOAT3& c, const XMFLOAT3& point)
        {
            const auto origin = XMLoadFloat3(&a);
            const auto normal = XMVector3Normalize(XMVector3Cross(XMLoadFloat3(&b) - origin, XMLoadFloat3(&c) - origin));
            return XMVectorGetX(XMVector3Dot(XMLoadFloat3(&point) - origin, normal)) < -HIT_EPSILON;
        }

        // -------------------------------------------------------------------
        // 正規化済みの方向に伸びるレイと三角形の交差判定。距離は命中時のみ更新
        // -------------------------------------------------------------------
        static bool rayHitTriangle(FXMVECTOR origin, FXMVECTOR direction, const XMFLOAT3& a,
            const XMFLOAT3& b, const XMFLOAT3& c, float& distance)
        {
            if(XMVector3Equal(direction, XMVectorZero())) return false;

            float hit;
            if(!TriangleTests::Intersects(origin, direction, XMLoadFloat3(&a), XMLoadFloat3(&b), XMLoadFloat3(&c), hit))
            {
                return false;
            }

            distance = hit;
            return true;
        }

        // -------------------------------------------------------------------
        // 原点を中心とする範囲から等速で出るまでの時間
        // -------------------------------------------------------------------
        static float exitTime(const XMFLOAT3& position, const XMFLOAT3& velocity, const XMFLOAT3& extent)
        {
            const auto time = [](float p, float v, float half)
            {
                if(std::abs(p) > half) return 0.0f;
                if(v == 0.0f) return (std::numeric_limits<float>::max)();
                return (std::copysign(half, v) - p) / v;
            };

            return (std::min)({time(position.x, velocity.x, extent.x),
                               time(position.y, velocity.y, extent.y),
                               time(position.z, velocity.z, extent.z)});
        }

        // -------------------------------------------------------------------
        // 球の中心から指定した距離以内に点があるか判定
        // -------------------------------------------------------------------
        static bool withinRadius(FXMVECTOR center, FXMVECTOR point, float radius)
        {
            return XMVectorGetX(XMVector3LengthSq(point - center)) <= radius * radius;
        }

        // -------------------------------------------------------------------
        // 球同士が重なった時に中心間を半径の比で分けた位置を求める
        // -------------------------------------------------------------------
        static bool sphereContact(const XMFLOAT3& a, float ra, const XMFLOAT3& b, float rb, XMFLOAT3& point)
        {
            const float radius = ra + rb;
            const auto start   = XMLoadFloat3(&a);
            const auto end     = XMLoadFloat3(&b);
            if(radius <= 0.0f || !withinRadius(start, end, radius)) return false;

            XMStoreFloat3(&point, XMVectorLerp(start, end, ra / radius));
            return true;
        }

        // -------------------------------------------------------------------
        // レイを直方体のローカル座標に戻して交点までの距離を求める
        // -------------------------------------------------------------------
        static bool rayBox(FXMVECTOR origin, FXMVECTOR direction, FXMVECTOR center,
            const XMFLOAT3& extents, const XMMATRIX& inverseRotation, float& distance)
        {
            const auto start = XMVector3TransformNormal(origin - center, inverseRotation);
            const auto ray   = XMVector3TransformNormal(direction, inverseRotation);
            const BoundingBox box(XMFLOAT3{}, extents);

            return box.Intersects(start, ray, distance);
        }

        // -------------------------------------------------------------------
        // 線分が平面の表から裏へ抜ける時の交点と終点の符号付き距離
        // -------------------------------------------------------------------
        static bool crossPlane(FXMVECTOR start, FXMVECTOR end, FXMVECTOR origin,
            GXMVECTOR normal, XMVECTOR& hit, float& distance)
        {
            const float from = XMVectorGetX(XMVector3Dot(start - origin, normal));
            const float to   = XMVectorGetX(XMVector3Dot(end - origin, normal));
            if(from < 0.0f || to >= 0.0f) return false;

            hit      = XMVectorLerp(start, end, from / (from - to));
            distance = to;
            return true;
        }

    private:
        static constexpr float HIT_EPSILON = 1.0e-5f; // 境界上とみなす距離

        // -------------------------------------------------------------------
        // 直線の左右を外積の符号で判別。許容誤差は線の長さに合わせる
        // -------------------------------------------------------------------
        static int lineSide(const XMFLOAT2& point, const XMFLOAT2& a, const XMFLOAT2& b)
        {
            const double dx = static_cast<double>(b.x) - a.x;
            const double dy = static_cast<double>(b.y) - a.y;
            const double px = static_cast<double>(point.x) - a.x;
            const double py = static_cast<double>(point.y) - a.y;

            const double lengthSq = dx * dx + dy * dy;
            const double cross    = dx * py - dy * px;
            if(lengthSq == 0.0) return px * px + py * py <= HIT_EPSILON * HIT_EPSILON ? 0 : 1;
            if(cross * cross <= HIT_EPSILON * HIT_EPSILON * lengthSq) return 0;
            return cross < 0.0 ? -1 : 1;
        }

        // -------------------------------------------------------------------
        // 直線上の点が両端の範囲に収まるか判定
        // -------------------------------------------------------------------
        static bool inBounds(const XMFLOAT2& point, const XMFLOAT2& a, const XMFLOAT2& b)
        {
            return point.x >= (std::min)(a.x, b.x) - HIT_EPSILON && point.x <= (std::max)(a.x, b.x) + HIT_EPSILON &&
                   point.y >= (std::min)(a.y, b.y) - HIT_EPSILON && point.y <= (std::max)(a.y, b.y) + HIT_EPSILON;
        }

        struct Triangle
        {
            XMFLOAT3 a, b, c;
            bool walkable;
            bool cameraIgnore; // 歩行判定には影響させない
            bool cameraSweepIgnore; // 細い装飾をカメラ球の判定から除外する
        };

        static XMFLOAT3 slideMove(const XMFLOAT3& start, XMFLOAT3 move, bool camera);
        static bool sweep(const XMFLOAT3& start, const XMFLOAT3& move, float& fraction, XMFLOAT3& normal, bool camera = false);
        static float nearestHit(FXMVECTOR origin, FXMVECTOR direction, float limit, bool groundOnly, bool camera = false);


        struct Obstacle
        {
            const Scene::PrimitiveModel* cube; // 詳細判定に使用する直方体
            XMFLOAT3 center;            // 外接球の中心
            XMFLOAT3 scale;             // 大きさの変更確認用
            float radius;               // 回転に依存しない外接球の半径
        };

        enum class Split
        {
            Midpoint, // 範囲の中心で分割
            Median    // 要素の中央値で分割
        };

        struct Node
        {
            BoundingBox bounds; // この枝全体を囲む範囲
            size_t first;       // 葉の先頭
            size_t count;       // 葉の要素数。枝では0
            size_t next;        // 部分木の直後
        };

        struct Tree
        {
            std::vector<Node> nodes;   // 深さ優先順のノード
            std::vector<size_t> order; // 元の配列の要素番号
        };

        // -------------------------------------------------------------------
        // 登録済みの木を全て削除
        // -------------------------------------------------------------------
        static void clearTree(Tree& tree)
        {
            tree.nodes.clear();
            tree.order.clear();
        }

        // -------------------------------------------------------------------
        // 指定範囲の木を追加。境界の拡張方法と分割用の中心座標は呼び出し側で指定
        // -------------------------------------------------------------------
        template<Split method, typename Expand, typename Center>
        static void append(Tree& tree, size_t first, size_t end, size_t leafSize, const Expand& expand, const Center& center)
        {
            if(first >= end) return;

            const size_t offset = tree.order.size();
            const size_t count  = end - first;
            tree.order.resize(offset + count);
            std::iota(tree.order.begin() + offset, tree.order.end(), first);
            build<method>(tree, offset, offset + count, (std::max)(leafSize, size_t{1}), expand, center);
        }

        // -------------------------------------------------------------------
        // レイの到達範囲を検索。近い交点が見つかったら以降の探索距離を縮める
        // -------------------------------------------------------------------
        template<typename Visit>
        static bool queryRay(const Tree& tree, FXMVECTOR origin, FXMVECTOR direction, const float& limit, const Visit& visit)
        {
            return traverse(tree, [&](const BoundingBox& bounds)
            {
                float distance;
                return bounds.Intersects(origin, direction, distance) && distance <= limit;
            }, visit);
        }

        // -------------------------------------------------------------------
        // 指定範囲と重なる葉を検索
        // -------------------------------------------------------------------
        template<typename Visit>
        static bool queryBox(const Tree& tree, const BoundingBox& area, const Visit& visit)
        {
            return traverse(tree, [&](const BoundingBox& bounds) { return area.Intersects(bounds); }, visit);
        }

        // -------------------------------------------------------------------
        // 最長軸で二分し、分割が片側に偏った場合は要素数で二分する
        // -------------------------------------------------------------------
        template<Split method, typename Expand, typename Center>
        static void build(Tree& tree, size_t first, size_t end, size_t leafSize, const Expand& expand, const Center& center)
        {
            const size_t index = tree.nodes.size();
            const size_t count = end - first;
            XMVECTOR low       = XMVectorReplicate(FLT_MAX);
            XMVECTOR high      = -low;

            for(size_t i = first; i < end; ++i)
            {
                expand(tree.order[i], low, high);
            }

            // 境界付近の丸め誤差を吸収する
            BoundingBox bounds;
            BoundingBox::CreateFromPoints(bounds, low, high);
            bounds.Extents.x += 0.001f;
            bounds.Extents.y += 0.001f;
            bounds.Extents.z += 0.001f;

            tree.nodes.push_back({bounds, first, count, index + 1});
            if(count <= leafSize) return;

            auto axis = &XMFLOAT3::x;
            if(bounds.Extents.y > bounds.Extents.*axis) axis = &XMFLOAT3::y;
            if(bounds.Extents.z > bounds.Extents.*axis) axis = &XMFLOAT3::z;

            size_t middle = first + count / 2;
            if constexpr(method == Split::Median)
            {
                // 障害物が一部に集中しても左右の個数を揃える
                std::nth_element(tree.order.begin() + first, tree.order.begin() + middle, tree.order.begin() + end,
                    [&](size_t a, size_t b)
                    {
                        return center(a, axis) < center(b, axis);
                    });
            }
            else
            {
                // 三角形の多い地形は一度の走査で振り分ける
                size_t split = first;
                for(size_t i = first; i < end; ++i)
                {
                    if(center(tree.order[i], axis) < bounds.Center.*axis)
                    {
                        if(i != split) std::swap(tree.order[i], tree.order[split]);
                        ++split;
                    }
                }

                if(split - first > count / 16 && end - split > count / 16) middle = split;
            }

            tree.nodes[index].count = 0;
            build<method>(tree, first, middle, leafSize, expand, center);
            build<method>(tree, middle, end, leafSize, expand, center);
            tree.nodes[index].next = tree.nodes.size();
        }

        // -------------------------------------------------------------------
        // 範囲外の枝を飛ばして深さ優先で探索。詳細判定が true を返したら終了
        // -------------------------------------------------------------------
        template<typename Test, typename Visit>
        static bool traverse(const Tree& tree, const Test& test, const Visit& visit)
        {
            for(size_t i = 0; i < tree.nodes.size();)
            {
                const auto& node = tree.nodes[i];
                if(!test(node.bounds))
                {
                    i = node.next;
                    continue;
                }

                ++i;
                for(size_t j = node.first; j < node.first + node.count; ++j)
                {
                    if(visit(tree.order[j])) return true;
                }
            }

            return false;
        }

        static bool intersectCube(const Scene::PrimitiveModel& part, FXMVECTOR origin, FXMVECTOR direction, float& distance);
        static XMVECTOR closestPoint(const Scene::PrimitiveModel& part, FXMVECTOR center);
        static void bounceSpark(const Scene::PrimitiveModel& part, Display::Particle& spark, const XMFLOAT3& previous);
        static bool intersectFlightBody(const Scene::Character& pilot, FXMVECTOR start, FXMVECTOR direction, float& distance);

        static void collectObstacles(Targets* targets, bool bounce);
        static bool intersectObstacles(FXMVECTOR origin, FXMVECTOR direction, float& nearest, bool visibility);

        inline static std::vector<Obstacle> mObstacles; // モデル一覧と同じ順序
        inline static std::vector<Triangle> mTriangles; // 歩行とカメラ用の地形

        inline static Tree mObstacleTree; // 射線と弾の判定
        inline static Tree mTerrainTree;  // 地形モデルごとの木

        using Contact = std::pair<const Scene::Model*, const Scene::Model*>;

        inline static std::set<Contact> mContacts; // 前回接触していたモデルの組
    };
}
