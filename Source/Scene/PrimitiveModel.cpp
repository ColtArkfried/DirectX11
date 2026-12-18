#include "../Scene.h"
#include "../Control.h"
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
    auto* sphere = ObjectManager::createObject<PrimitiveModel>(L"sphere");
    if(!sphere) return;

    constexpr float DIAMETER = 2.0f * SPHERE_RADIUS;
    sphere->setScale(DIAMETER, DIAMETER, DIAMETER);
    sphere->setPosition(origin);
    sphere->mDirection         = direction;
    sphere->mRemainingDistance = 60.0f;
}

// -------------------------------------------------------------------
// プリミティブの移動と当たり判定
// -------------------------------------------------------------------
void PrimitiveModel::update()
{
    if(mRemainingDistance > 0.0f)
    {
        const float travel = (std::min)(mRemainingDistance, SPHERE_SPEED * Display::FrameController::getDeltaTime());
        XMFLOAT3 position;
        if(CollisionSystem::sweepSphere(*this, travel, SPHERE_RADIUS, position))
        {
            EffectSystem::emit(EffectEvent::eContact, position);
            deleteObject();
            return;
        }

        setPosition(position);
        mRemainingDistance -= travel;
        if(mRemainingDistance <= 0.0f) deleteObject();
    }

    Model::update();
}
