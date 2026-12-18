#pragma once

#include "BaseObject.h"
#include <optional>

namespace Ark::Utility
{
    class CollisionSystem;
}

namespace Ark::Control
{
    class CharacterController;
    class CameraController;
}

namespace Ark::Scene
{
    class Model;
    class SkinnedModel;

    enum class CharacterControl { Default, None, User, Program, Both };

    // シーン共通の飛行設定(距離はワールド単位、角速度は度/秒)
    struct FlightSettings
    {
        std::optional<XMFLOAT3> mapHalfExtents;
        std::optional<XMFLOAT3> laserHalfExtents;

        bool enabled      = false;
        float minSpeed    = 0.0f;
        float cruiseSpeed = 4.8f;
        float maxSpeed    = 14.0f;
        float boostSpeed  = 24.0f;

        float maxTurnSpeed    = 120.0f;
        float cruiseTurnSpeed = 90.0f;
        float fastTurnSpeed   = 60.0f;
        float minTurnSpeed    = 30.0f;

        float enemyCruiseSpeed = 3.5f;
        float enemyMaxSpeed    = 9.0f;
        float pursuitDistance  = 15.0f;
        float detectionRange   = 65.0f;
        float attackRange      = 65.0f;

        float laserSpeed    = 72.0f;
        float laserLifetime = 1.8f;
        float farClip       = 1000.0f;

        float boostDuration = 4.0f; // 満タンから使い切るまでの秒数
        float boostRecovery = 8.0f; // 空から全回復するまでの秒数

        float missileRange  = 350.0f;
        float missileSpeed  = 120.0f;
        float missileReload = 2.0f;
        float flareReload   = 6.0f;
    };

    struct CharacterSettings
    {
        WString id; // プログラムから指定する識別子
        CharacterControl control = CharacterControl::Default;
        bool flight              = false; // 重力を使わず空間を移動する
        bool enemy               = false; // 自律飛行する敵機
        float modelYaw           = 0.0f; // 進行方向に対する描画モデルの水平補正角（ラジアン）
    };

    struct CharacterCommand
    {
        float x        = 0.0f; // ワールド座標の移動方向
        float z        = 0.0f;
        bool run       = false;
        bool jump      = false;
        float y        = 0.0f; // 飛行時の上下方向
        float throttle = 1.0f; // 飛行速度の倍率
        float bank     = 0.0f; // 機体の傾き（ラジアン）
    };

    // 描画モデルに付随する1体分の移動・接地・モーション状態
    class Character : public BaseObject
    {
    public:
        Character(Model& model, const CharacterSettings& settings);
        void setup(void) override;
        void update(void) override;
        void cleanup(void) override;

        const Model& getModel(void) const { return mModel; }
        const WString& id() const { return mSettings.id; }
        CharacterControl control() const { return mSettings.control; }
        bool isEnemy() const { return mSettings.enemy; }
        bool isFlightTarget() const { return mSettings.flight && (acceptsUser() || isEnemy()); }
        static constexpr float TARGET_RADIUS = 0.18f; // 画面の短辺に対する捕捉円の半径
        static constexpr int ROUNDS_PER_WING = 10;
        int leftAmmo() const { return mRounds / 2; }
        int rightAmmo() const { return (mRounds + 1) / 2; }
        float reloadSeconds() const { return mRounds == 0 ? mFireDelay : 0.0f; }
        bool usesMissiles() const { return mUseMissiles; }
        bool hasLock() const { return mLocked; }
        bool isTracking() const { return mTracking; }
        const WString& targetId() const { return mTargetId; }
        float missileDelay() const { return mMissileDelay; }
        float flareDelay() const { return mFlareDelay; }
        bool flareActive() const { return mFlareTime > 0.0f; }
        float boostCharge() const { return mBoostCharge; }
        bool boostEmpty() const { return mBoostEmpty; }
        bool acceptsUser() const;
        bool isControlled() const;
        bool isActive() const;
        bool submit(const CharacterCommand& command);
        XMFLOAT3 feet() const;

        // -------------------------------------------------------------------
        // 追尾と当たり判定に使う機体の中心座標
        // -------------------------------------------------------------------
        XMVECTOR flightCenter() const
        {
            const auto pos = feet();
            return XMLoadFloat3(&pos) + XMVectorSet(0, mFocusHeight, 0, 0);
        }

        // -------------------------------------------------------------------
        // 通常の最高速を超えた分をブーストの強さに変換
        // -------------------------------------------------------------------
        float boostRatio(const FlightSettings& settings) const
        {
            return std::clamp((flightSpeed() - settings.maxSpeed) / (settings.boostSpeed - settings.maxSpeed), 0.0f, 1.0f);
        }

        float flightSpeed() const { return XMVectorGetX(XMVector3Length(XMLoadFloat3(&mFlightVelocity))); }
        float facing() const { return mFacing; }
        float focusHeight() const { return mFocusHeight; }

    private:
        friend class Utility::CollisionSystem;

        friend class Control::CharacterController;
        friend class Control::CameraController;

        struct FlightInput
        {
            XMFLOAT2 stick; // キーによる左右と上下の入力
            XMFLOAT2 mouse; // マウスによる角速度
            bool accelerate;
            bool brake;
            bool boost;
            bool switchWeapon;
        };

        CharacterCommand steer(float dt, const FlightInput& input, const Character* enemy);
        void updateWeapons(float dt, bool firing, bool flare, const Character* target);
        void updateLasers(float dt, bool firing);

        bool spawn(bool city);
        void move(float dt, const CharacterCommand& input);
        void place(const XMFLOAT3& feet);

        enum class FlightState { Search, Pursue, Attack };

        XMFLOAT4 mFlightOrientation = {0, 0, 0, 1}; // 旋回時の傾きを加える前の飛行姿勢
        float mFlightSpeed          = 0.0f;         // 飛行速度
        float mTurnRate             = 0.0f;         // 水平旋回の角速度
        float mPitchRate            = 0.0f;         // 機首の上下の角速度

        FlightState mFlightState = FlightState::Search;
        XMFLOAT3 mFlightVelocity = {}; // 前回の移動速度(偏差射撃用)
        float mPursuitTime       = 0.0f; // 見失わずに追跡した秒数

        int mRounds      = 2 * ROUNDS_PER_WING; // 偶数なら左翼、奇数なら右翼が次の発射位置
        float mFireDelay = 0.0f;                // 次の発射または再装填完了までの秒数

        WString mTargetId; // 追尾中の敵機を固定する
        bool mTracking    = false;
        bool mLocked      = false;
        bool mUseMissiles = false;

        float mMissileDelay = 0.0f;
        float mFlareDelay   = 0.0f;
        float mFlareTime    = 0.0f;

        float mBoostCharge = 1.0f;
        bool mBoostEmpty   = false; // 使い切った直後の再加速を防ぐ

        bool mCity = false; // 街路での接地判定

        Model& mModel; // 描画を担当するモデル
        SkinnedModel* mSkinned; // 人型だけボーンを更新する

        CharacterSettings mSettings;
        std::optional<CharacterCommand> mPending; // 次の更新で1回だけ消費する

        XMFLOAT3 mSpawn     = {};   // 足元の復帰地点
        float mOriginHeight = 0.0f; // 足元から描画原点まで
        float mFocusHeight  = 1.0f;

        float mRadiusX = 0.36f;
        float mRadiusZ = 0.36f;
        float mHeight  = 1.75f;

        float mFacing   = 0.0f;
        float mVelocity = 0.0f;
        float mAirTime  = 0.0f;
        float mLanding  = 0.0f;
    };
}
