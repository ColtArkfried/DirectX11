#pragma once

// COMポインタとDirectX関連のインクルード
#include "../Common.h"
#include <d3d11.h>
#include <d3dcompiler.h>
#include <unordered_map>
#include <filesystem>

// -------------------------------------------------------------------
// namespace Ark::Device;
// -------------------------------------------------------------------
namespace Ark
{
    namespace Device
    {
        // -------------------------------------------------------------------
        // DirectX制御クラス
        // -------------------------------------------------------------------
        class DirectXManager
        {
        public:

            struct CONSTANT_BUFFER
            {
                XMFLOAT4X4 world;
                XMFLOAT4X4 view;
                XMFLOAT4X4 projection;
                XMFLOAT4   baseColor;   // リニア色と単色表示フラグ
                XMFLOAT4   surface;     // 粗さと金属度
                XMFLOAT4   normalScale; // 非等方スケール時の法線補正
            };

            // DirectXデバイスを生成する
            static bool setup(const HWND& hwnd, const UINT& width, const UINT& height);

            // リソースの開放
            static void  cleanup(void);

            static void present(void);

            static ComPtr<ID3D11Device>           getDevice(void);
            static ComPtr<ID3D11DeviceContext>    getContext(void);
            static ComPtr<IDXGISwapChain>         getSwapChain(void);

            static ComPtr<ID3D11Buffer> getConstantBuffer(void);
            static ComPtr<ID3D11SamplerState> getSamplerState(void);
            static void bindSceneSamplers(ID3D11DeviceContext* context);

            static bool setWVPMatrices(const XMVECTOR& eye, const XMVECTOR& up, const float& fov = 75.0f, const float& nearZ = 0.1f, const float& farZ = 100.0f);

            // ---- リソースの作成(キャッシュは持たない。呼び出し側で保持と解放を行う) ----

            // バッファを作る(data が nullptr の場合は初期データなし)
            static bool createBuffer(const void* data, UINT byteWidth, UINT bindFlags, ID3D11Buffer** out);

            // オブジェクトごとに行列転送用の定数バッファを作る
            static bool createConstantBuffer(ID3D11Buffer** out);

            // 画像ファイルからテクスチャ(SRV)を作る
            static bool createTexture(const WString& filePath, ID3D11ShaderResourceView** out, UINT maxSize = 0, bool srgb = true);
            static bool createCubeTexture(const WString& filePath, ID3D11ShaderResourceView** out);

            // 指定したHLSLをコンパイルして、シェーダーとインプットレイアウトを作る
            static bool createShader(const WString& hlslPath, const D3D11_INPUT_ELEMENT_DESC* layoutDesc, UINT numElements,
                                              ID3D11VertexShader** outVS, ID3D11PixelShader** outPS, ID3D11InputLayout** outLayout);

            static HRESULT compileShader(const WString& path, const String& entryPoint, const String& target, ID3D10Blob** blobOut);

        private:

            // クラスをインスタンス化せず関数を呼び出す設計のため削除
            DirectXManager(void) = delete;
            DirectXManager(const DirectXManager&) = delete;
            ~DirectXManager(void) = delete;
            DirectXManager& operator=(const DirectXManager&) = delete;

            static bool createDevice(void);
            static bool createSwapChain(const HWND& hwnd, const UINT& width, const UINT& height);
            static bool createConstantBuffer(void);
            static bool createSamplerState(void);

            static ComPtr<ID3D11Device>           mDevice;
            static ComPtr<ID3D11DeviceContext>    mContext;
            static ComPtr<IDXGISwapChain>         mSwapChain;
            static ComPtr<ID3D11SamplerState>     mSamplerState;
            static ComPtr<ID3D11SamplerState>     mShadowSampler;

            static ComPtr<ID3D11Buffer>           mConstantBuffer;

            static D3D_DRIVER_TYPE   mDriverType;
            static D3D_FEATURE_LEVEL mFeatureLevel;
            static DXGI_FORMAT       mBufferFormat;

        };

    }
}
