#pragma once

#include "../Common.h"
#include <optional>

namespace Ark::Scene
{
    class Model;
    class SkinnedModel;
    class StreetCollision;

    enum class CharacterControl { Default, None, User, Program, Both };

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
    class Character
    {
    public:
        Character(Model& model, const CharacterSettings& settings);
        const WString& id() const { return mSettings.id; }
        CharacterControl control() const { return mSettings.control; }
        bool isEnemy() const { return mSettings.enemy; }
        bool isFlightTarget() const { return mSettings.flight && (acceptsUser() || isEnemy()); }
        bool intersectFlightBody(FXMVECTOR start, FXMVECTOR direction, float& distance) const;
        static constexpr int ROUNDS_PER_WING = 10;
        int leftAmmo() const { return mRounds / 2; }
        int rightAmmo() const { return (mRounds + 1) / 2; }
        float reloadSeconds() const { return mRounds == 0 ? mFireDelay : 0.0f; }
        bool acceptsUser() const;
        bool isControlled() const;
        bool submit(const CharacterCommand& command);
        XMFLOAT3 feet() const;
        float facing() const { return mFacing; }
        float focusHeight() const { return mFocusHeight; }

    private:
        friend class CharacterController;
        bool setup(const StreetCollision* streets);
        void update(float dt, const CharacterCommand& input, const StreetCollision* streets);
        void place(const XMFLOAT3& feet);

        enum class FlightState { Search, Pursue, Attack };

        FlightState mFlightState = FlightState::Search;
        float mPursuitTime       = 0.0f; // 見失わずに追跡した秒数

        int mRounds      = 2 * ROUNDS_PER_WING; // 偶数なら左翼、奇数なら右翼が次の発射位置
        float mFireDelay = 0.0f;                // 次の発射または再装填完了までの秒数

        Model& mModel;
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
