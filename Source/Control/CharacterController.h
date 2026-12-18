#pragma once

#include "../Scene/Character.h"

namespace Ark::Control
{
    // プレイヤーの入力と敵機の行動を操作命令に変換
    class CharacterController
    {
    public:
        CharacterController(void) = delete;

        static void forget(const Scene::Model* model);
        static bool setup(bool city, const WString& shaderPath = {}, bool useFallback = true);
        static const Scene::Character* player();
        static bool isActive() { return mPlayer != nullptr; }
        static bool submit(const WString& id, const Scene::CharacterCommand& command);
        static void update(bool firing = false);

    private:
        friend class Scene::Character;
        static Scene::CharacterCommand command(Scene::Character& pilot, float dt, bool& attack);
        static Scene::CharacterCommand readInput(float dt);
        static Scene::CharacterCommand readFlightInput(float dt);
        static Scene::CharacterCommand steerEnemy(Scene::Character& pilot, float dt, bool& firing);
        static const Scene::Character* selectTarget(Scene::Character& pilot, bool tracking);

        inline static Scene::Model* mPlayer = nullptr; // 操作対象

        inline static float mMoveYaw = 0.0f; // 移動入力を開始したときの水平角
        inline static int mInputX    = 0;    // 前回の左右入力
        inline static int mInputZ    = 0;    // 前回の前後入力
    };
}
