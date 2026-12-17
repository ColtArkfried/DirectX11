#pragma once

#include "TextureModel.h"

namespace Ark::Scene
{
    // テスト用の基本形状。頂点形式はテクスチャモデルと共通
    class PrimitiveModel : public Model
    {
    public:

        using VERTEX = TextureModel::VERTEX;
        static constexpr auto& VERTEX_INFO          = TextureModel::VERTEX_INFO;
        static constexpr const wchar_t* SHADER_PATH = L"Shader/Primitive.hlsl";

        static void launchSphere(const XMFLOAT3& origin, const XMFLOAT3& direction);
        void update() override;
        bool isCube() const { return mShape == L"cube"; }
        bool isFloor() const { return mShape == L"floor"; }
        bool intersectCube(FXMVECTOR origin, FXMVECTOR direction, float& distance) const;
        void bounceSpark(Particle& spark, const XMFLOAT3& previous) const;
        void draw(const RenderContext& rc) override { drawMeshes(rc); }

    private:
        friend class ObjectManager;
        void setShape(const WString& key) { mShape = key; }
        XMVECTOR closestPoint(FXMVECTOR center) const;

        WString mShape;                    // 描画と接触判定に使う基本形状

        XMFLOAT3 mDirection      = {};   // 飛行方向
        float mRemainingDistance = 0.0f; // 飛行中の球だけ正の値を持つ
    };
}
