#include "../Scene.h"
#include "../Utility.h"
#include "../Display.h"
#include <algorithm>
#include <cmath>

namespace
{
    constexpr float SPHERE_RADIUS = 0.1f;
    constexpr float SPHERE_SPEED  = 12.0f;
}

// -------------------------------------------------------------------
// 球の発射
// -------------------------------------------------------------------
void PrimitiveModel::launchSphere(const XMFLOAT3& origin, const XMFLOAT3& direction)
{
    auto* sphere = ObjectManager::createModel<PrimitiveModel>(L"sphere");
    if(!sphere) return;

    constexpr float DIAMETER = 2.0f * SPHERE_RADIUS;
    sphere->setScale(DIAMETER, DIAMETER, DIAMETER);
    sphere->setPosition(origin);
    sphere->mDirection         = direction;
    sphere->mRemainingDistance = 60.0f;
}

// -------------------------------------------------------------------
// 直方体とレイの交差判定
// -------------------------------------------------------------------
bool PrimitiveModel::intersectCube(FXMVECTOR origin, FXMVECTOR direction, float& distance) const
{
    if(!isCube()) return false;

    // ローカル空間に戻し、回転した薄い破片も線分で判定する
    BoundingBox box;
    box.Center = {};
    XMStoreFloat3(&box.Extents, XMVectorAbs(XMLoadFloat3(&mScale)) * 0.5f);
    const auto start = XMVector3TransformNormal(origin - XMLoadFloat3(&mPosition), mInverseRotation);
    const auto ray   = XMVector3TransformNormal(direction, mInverseRotation);

    return box.Intersects(start, ray, distance);
}

// -------------------------------------------------------------------
// 指定位置に最も近い点を取得
// -------------------------------------------------------------------
XMVECTOR PrimitiveModel::closestPoint(FXMVECTOR center) const
{
    const XMVECTOR origin = XMLoadFloat3(&mPosition);
    const XMVECTOR offset = center - origin;
    XMVECTOR half         = XMVectorAbs(XMLoadFloat3(&mScale)) * 0.5f;

    if(mShape == L"sphere")
    {
        return origin + XMVector3ClampLength(offset, 0.0f, XMVectorGetX(half));
    }

    // 回転を戻して各辺の範囲に収める。床は厚さゼロの長方形として扱う
    if(mShape == L"floor") half = XMVectorSetY(half, 0.0f);
    if(!mHasRotation) return origin + XMVectorClamp(offset, -half, half);

    // ローカル座標で最近点を計算
    const XMVECTOR local = XMVector3TransformNormal(offset, mInverseRotation);
    return origin + XMVector3TransformNormal(XMVectorClamp(local, -half, half), mRotationMatrix);
}

// -------------------------------------------------------------------
// 床面を上から横切った位置が床の範囲内なら、法線方向と接線方向の速度を減衰させる
// -------------------------------------------------------------------
void PrimitiveModel::bounceSpark(Particle& spark, const XMFLOAT3& previous) const
{
    const XMVECTOR normal = mRotationMatrix.r[1];
    const XMVECTOR origin = XMLoadFloat3(&mPosition);
    const XMVECTOR start  = XMLoadFloat3(&previous);
    const XMVECTOR end    = XMLoadFloat3(&spark.position);
    const float from      = XMVectorGetX(XMVector3Dot(start - origin, normal));
    const float to        = XMVectorGetX(XMVector3Dot(end - origin, normal));
    if(from < 0.0f || to >= 0.0f) return;

    const XMVECTOR hit = XMVectorLerp(start, end, from / (from - to));
    if(XMVectorGetX(XMVector3LengthSq(hit - closestPoint(hit))) > 1.0e-6f) return;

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
// プリミティブの移動と当たり判定
// -------------------------------------------------------------------
void PrimitiveModel::update()
{
    if(mRemainingDistance > 0.0f)
    {
        // 薄い床を通り抜けないよう、半径以下の間隔で移動経路を調べる
        const float travel   = (std::min)(mRemainingDistance, SPHERE_SPEED * Display::FrameController::getDeltaTime());
        const int steps      = (std::max)(1, static_cast<int>(std::ceil(travel / SPHERE_RADIUS)));
        const XMVECTOR start = XMLoadFloat3(&mPosition);
        const XMVECTOR step  = XMLoadFloat3(&mDirection) * (travel / steps);

        for(int i = 1; i <= steps; ++i)
        {
            const XMVECTOR center = start + step * static_cast<float>(i);
            for(const Model* model : ObjectManager::getModels())
            {
                const auto* target = dynamic_cast<const PrimitiveModel*>(model);
                if(!target || target->mRemainingDistance > 0.0f ||
                   target->getDeleteFlag() || !target->getProcessFlag()) continue;

                const XMVECTOR point = target->closestPoint(center);
                if(XMVectorGetX(XMVector3LengthSq(center - point)) > SPHERE_RADIUS * SPHERE_RADIUS) continue;

                XMFLOAT3 contact;

                // 壁の手前に発光の中心を置く
                XMStoreFloat3(&contact, point + (center - point) * 2.0f);
                ObjectManager::emitEffect(EffectEvent::eContact, contact);
                deleteObject();
                return;
            }
        }

        XMFLOAT3 position;
        XMStoreFloat3(&position, start + step * static_cast<float>(steps));
        setPosition(position);
        mRemainingDistance -= travel;
        if(mRemainingDistance <= 0.0f) deleteObject();
    }

    Model::update();
}

// -------------------------------------------------------------------
// ファイルから読み込むモデルと同じバッファ生成・キャッシュ処理に渡す
// -------------------------------------------------------------------
bool ObjectManager::buildPrimitive(const WString& key, IMPORTED_MODEL& out)
{
    auto& mesh = out.meshes.emplace_back();

    // 面の中心と二つの辺方向から、法線を共有しない四頂点を作る
    auto face = [&](XMVECTOR center, XMVECTOR right, XMVECTOR down, bool floor)
    {
        const auto base = static_cast<uint32_t>(mesh.positions.size());
        XMFLOAT3 normal;
        XMStoreFloat3(&normal, XMVector3Cross(right, down));

        for(int i = 0; i < 4; ++i)
        {
            float u = static_cast<float>(i % 2);
            float v = static_cast<float>(i / 2);
            XMFLOAT3 position;
            XMStoreFloat3(&position, center + right * (u - 0.5f) + down * (v - 0.5f));
            mesh.positions.push_back(position);
            mesh.normals.push_back(normal);

            // 床は負の UV で識別し、シェーダー側でワールド座標から目盛りを作る
            mesh.uvs.emplace_back(floor ? -1.0f : u, v);
        }

        mesh.indices.insert(mesh.indices.end(), {base, base + 1, base + 2, base + 2, base + 1, base + 3});
    };

    const XMVECTOR x = g_XMIdentityR0;
    const XMVECTOR y = g_XMIdentityR1;
    const XMVECTOR z = g_XMIdentityR2;

    if(key == L"floor")
    {
        face(XMVectorZero(), x, -z, true);
    }

    else if(key == L"cube")
    {
        face(-z * 0.5f, x, -y, false);
        face(z * 0.5f, -x, -y, false);
        face(x * 0.5f, z, -y, false);
        face(-x * 0.5f, -z, -y, false);
        face(y * 0.5f, x, -z, false);
        face(-y * 0.5f, x, z, false);
    }

    else if(key == L"sphere")
    {
        // 経度の継ぎ目は頂点を分け、極では面積ゼロの三角形を作らない
        constexpr uint32_t SLICES = 96;
        constexpr uint32_t STACKS = 48;

        // 球の頂点データ作成
        for(uint32_t row = 0; row <= STACKS; ++row)
        {
            const float v = static_cast<float>(row) / STACKS;

            // 分割位置から直接四捨五入し、丸め誤差の累積を避ける
            const auto latitude = Utility::sinCosDegrees((row * 180 + STACKS / 2) / STACKS);

            for(uint32_t col = 0; col <= SLICES; ++col)
            {
                const float u        = static_cast<float>(col) / SLICES;
                const auto longitude = Utility::sinCosDegrees((col * 360 + SLICES / 2) / SLICES);
                XMFLOAT3 n(latitude.sine * longitude.cosine, latitude.cosine, latitude.sine * longitude.sine);
                mesh.positions.emplace_back(n.x * 0.5f, n.y * 0.5f, n.z * 0.5f);
                mesh.normals.push_back(n);
                mesh.uvs.emplace_back(u * 12.0f, v * 6.0f);
                if(row == STACKS || col == SLICES) continue;

                const uint32_t a = row * (SLICES + 1) + col;
                const uint32_t b = a + SLICES + 1;
                if(row != 0) mesh.indices.insert(mesh.indices.end(), {a, a + 1, b});
                if(row + 1 != STACKS) mesh.indices.insert(mesh.indices.end(), {b, a + 1, b + 1});
            }
        }
    }
    else
    {
        DUMP(L"未対応の基本形状です: %ls", key.c_str());
        return false;
    }

    auto material = std::make_shared<MATERIAL>();
    material->name = L"white";
    out.materials.push_back(material);
    out.materialKeys.push_back(L"primitive:" + key + L":white");
    return true;
}
