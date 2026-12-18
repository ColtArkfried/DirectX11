#pragma once

#include "RenderTarget.h"

namespace Ark::Display
{
    class ScreenReflections
    {
    public:
        ScreenReflections(void) = delete;

        static bool setup(const RenderTarget& scene);
        static void begin(ID3D11DeviceContext* context);
        static void end(ID3D11DeviceContext* context);
        static ID3D11ShaderResourceView* composite(ID3D11DeviceContext* context, ID3D11ShaderResourceView* scene);
        static void cleanup(void);

    private:

        static constexpr const wchar_t* SHADER_PATH = L"Shader/ScreenReflections.hlsl";

        struct Surface
        {
            ComPtr<ID3D11Texture2D> samples; // MSAA時のみ使用
            ComPtr<ID3D11Texture2D> texture;
            ComPtr<ID3D11RenderTargetView> target;
            ComPtr<ID3D11ShaderResourceView> view;
        };

        inline static Surface mNormal;     // カメラ空間の法線と粗さ
        inline static Surface mSpecular;   // 環境反射の重みと被覆率
        inline static Surface mResult;     // 反射合成後のHDR画像

        inline static ComPtr<ID3D11PixelShader> mShader; // 反射合成用
    };
}
