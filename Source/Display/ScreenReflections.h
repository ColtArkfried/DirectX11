#pragma once

#include "RenderTarget.h"

namespace Ark::Display
{
    class ScreenReflections
    {
    public:
        bool setup(const RenderTarget& scene);
        void begin(ID3D11DeviceContext* context) const;
        void end(ID3D11DeviceContext* context) const;
        ID3D11ShaderResourceView* composite(ID3D11DeviceContext* context, ID3D11ShaderResourceView* scene) const;

    private:
        struct Surface
        {
            ComPtr<ID3D11Texture2D> samples; // MSAA時のみ使用
            ComPtr<ID3D11Texture2D> texture;
            ComPtr<ID3D11RenderTargetView> target;
            ComPtr<ID3D11ShaderResourceView> view;
        };

        Surface mNormal;     // カメラ空間の法線と粗さ
        Surface mSpecular;   // 環境反射の重みと被覆率
        Surface mResult;     // 反射合成後のHDR画像

        ComPtr<ID3D11PixelShader> mShader;
    };
}
