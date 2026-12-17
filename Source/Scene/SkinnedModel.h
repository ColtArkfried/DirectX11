#pragma once

#include "Model.h"

namespace Ark::Scene
{
    // ボーンのローカル姿勢を補間し、描画パス間で同じ行列を共有する
    class SkinnedModel : public Model
    {
    public:
        enum class Motion { Idle, Walk, Run, Jump, Air, WalkLand, RunLand, Count };

        bool loadCharacter(const WString& shaderPath = {});
        void update() override;
        void animate(Motion motion, float seconds);
        void draw(const RenderContext& rc) override { drawMeshes(rc); }

        static constexpr const wchar_t* SHADER_PATH = L"Shader/Skinned.hlsl";
        static constexpr D3D11_INPUT_ELEMENT_DESC VERTEX_INFO[] =
        {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TANGENT", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 32, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"BLENDINDICES", 0, DXGI_FORMAT_R32G32B32A32_UINT, 0, 44, D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 60, D3D11_INPUT_PER_VERTEX_DATA, 0}
        };

    private:
        struct Pose
        {
            XMFLOAT4 rotation = {0, 0, 0, 1};
            XMFLOAT3 position = {};
        };

        struct Joint
        {
            String name;
            int parent;
            int bone = -1;
            Pose bind;
            Pose current;
            Pose previous;
            XMMATRIX global = XMMatrixIdentity();
        };

        struct Clip
        {
            float duration = 0;
            std::vector<std::vector<Pose>> frames; // 固定間隔でサンプリングしたローカル姿勢
        };

        static constexpr size_t MAX_BONES = 96;
        bool loadClip(Clip& clip, const String& path);

        std::vector<Joint> mJoints;
        std::vector<XMMATRIX> mOffsets; // バインド姿勢の逆行列
        std::array<Clip, static_cast<size_t>(Motion::Count)> mClips;

        Motion mMotion = Motion::Idle;
        float mTime    = 0.0f;
        float mBlend   = 1.0f;
    };
}
