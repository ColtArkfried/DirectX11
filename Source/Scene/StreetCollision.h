#pragma once

#include "../Common.h"
#include <DirectXCollision.h>

namespace Ark::Scene
{
    class Model;

    // 街路付近の三角形を境界ボックスの階層にまとめ、移動とカメラの判定に共用する
    class StreetCollision
    {
    public:
        void add(Model& model, float streetHeight);
        float groundAt(const XMFLOAT3& position, float step) const;
        static constexpr float STEP_HEIGHT = 0.27f; // 歩行時にまたげる段差
        XMFLOAT3 slide(const XMFLOAT3& start, const XMFLOAT3& destination) const;
        bool blocked(const XMFLOAT3& position) const;
        XMFLOAT3 slideCamera(const XMFLOAT3& start, const XMFLOAT3& move) const;
        XMFLOAT3 cameraPosition(const XMFLOAT3& focus, const XMFLOAT3& move) const;
        bool cameraBlocked(const XMFLOAT3& start, const XMFLOAT3& move, XMFLOAT3& normal) const;
        float cameraCoverage(FXMVECTOR eye, FXMVECTOR focus, float halfWidth) const;
        bool cameraBlockedIgnoring(FXMVECTOR start, FXMVECTOR move, float& fraction) const;
        bool cameraPositionClear(FXMVECTOR position) const;
        bool cameraOccluded(FXMVECTOR focus, FXMVECTOR back, float distance) const;
        float cameraDistance(FXMVECTOR focus, FXMVECTOR back, float distance) const;

    private:
        struct Triangle
        {
            XMFLOAT3 a, b, c;
            bool walkable;
            bool cameraIgnore; // 歩行判定には影響させない
            bool cameraSweepIgnore; // 細い装飾をカメラ球の判定から除外する
        };
        struct Node
        {
            BoundingBox bounds;
            size_t first; // 葉に格納した三角形の先頭
            size_t count; // 内部ノードでは0
            size_t next;  // 部分木の直後のノード
        };

        XMFLOAT3 slideMove(const XMFLOAT3& start, XMFLOAT3 move, bool camera) const;
        bool sweep(const XMFLOAT3& start, const XMFLOAT3& move, float& fraction, XMFLOAT3& normal, bool camera = false) const;
        void build(size_t first, size_t end);
        float nearestHit(FXMVECTOR origin, FXMVECTOR direction, float limit, bool groundOnly, bool camera = false) const;

        std::vector<Triangle> mTriangles;
        std::vector<Node> mNodes; // 深さ優先順。モデルごとの木を連続して保持
    };
}
