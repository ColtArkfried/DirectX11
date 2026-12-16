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
    };

    struct CharacterCommand
    {
        float x = 0.0f; // ワールド座標の移動方向
        float z = 0.0f;
        bool run = false;
        bool jump = false;
    };

    // 描画モデルに付随する1体分の移動・接地・モーション状態
    class Character
    {
    public:
        Character(Model& model, const CharacterSettings& settings);
        const WString& id() const { return mSettings.id; }
        CharacterControl control() const { return mSettings.control; }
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

        Model& mModel;
        SkinnedModel* mSkinned; // 人型だけボーンを更新する
        CharacterSettings mSettings;
        std::optional<CharacterCommand> mPending; // 次の更新で1回だけ消費する
        XMFLOAT3 mSpawn = {}; // 足元の復帰地点
        float mOriginHeight = 0.0f; // 足元から描画原点まで
        float mFocusHeight = 1.0f;
        float mRadiusX = 0.36f;
        float mRadiusZ = 0.36f;
        float mHeight = 1.75f;
        float mFacing = 0.0f;
        float mVelocity = 0.0f;
        float mAirTime = 0.0f;
        float mLanding = 0.0f;
    };
}
