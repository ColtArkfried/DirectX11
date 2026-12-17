#include "../Common.h"
#include "../Device.h"

#include <WICTextureLoader.h>
#include <wincodec.h>

// -------------------------------------------------------------------
// スタティックメンバー
// -------------------------------------------------------------------
ComPtr<ID3D11Device>           DirectXManager::mDevice         = nullptr;
ComPtr<ID3D11DeviceContext>    DirectXManager::mContext        = nullptr;
ComPtr<IDXGISwapChain>         DirectXManager::mSwapChain      = nullptr;
ComPtr<ID3D11Buffer>           DirectXManager::mConstantBuffer = nullptr;
ComPtr<ID3D11SamplerState>     DirectXManager::mSamplerState   = nullptr;
ComPtr<ID3D11SamplerState>     DirectXManager::mShadowSampler  = nullptr;

D3D_DRIVER_TYPE   DirectXManager::mDriverType   = D3D_DRIVER_TYPE_HARDWARE;
D3D_FEATURE_LEVEL DirectXManager::mFeatureLevel = D3D_FEATURE_LEVEL_11_0;
DXGI_FORMAT       DirectXManager::mBufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM;

// -------------------------------------------------------------------
// DirectX11の初期化
// -------------------------------------------------------------------
bool DirectXManager::setup(const HWND& hwnd, const UINT& width, const UINT& height)
{
    if(!createDevice() || !createSwapChain(hwnd, width, height) || !createSamplerState())
    {
        cleanup();
        return false;
    }

    return true;
}

// -------------------------------------------------------------------
// リソースの破棄
// -------------------------------------------------------------------
void DirectXManager::cleanup(void)
{
    if(DirectXManager::mContext)
    {
        DirectXManager::mContext->ClearState();
    }

    DirectXManager::mConstantBuffer.Reset();
    mSamplerState.Reset();
    mShadowSampler.Reset();
    DirectXManager::mContext.Reset();
    DirectXManager::mSwapChain.Reset();
    DirectXManager::mDevice.Reset();
}

// -------------------------------------------------------------------
// デバイスとデバイスコンテキストを作成
// -------------------------------------------------------------------
bool DirectXManager::createDevice(void)
{
    try
    {
        if((DirectXManager::mDevice != nullptr) || (DirectXManager::mContext != nullptr))
        {
            throw(L"エラー:既に初期化されています");
        }

        // デバッグ時にエラー詳細を有効化する
        UINT creationFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
    #ifdef _DEBUG
        creationFlags |= D3D11_CREATE_DEVICE_DEBUG;
    #endif

        D3D_FEATURE_LEVEL featureLevels[] =
        {
            D3D_FEATURE_LEVEL_11_1,	// Direct3D 11.1  ShaderModel 5
            D3D_FEATURE_LEVEL_11_0,	// Direct3D 11    ShaderModel 5
            D3D_FEATURE_LEVEL_10_1,	// Direct3D 10.1  ShaderModel 4
            D3D_FEATURE_LEVEL_10_0,	// Direct3D 10.0  ShaderModel 4
            D3D_FEATURE_LEVEL_9_3,	// Direct3D 9.3   ShaderModel 3
            D3D_FEATURE_LEVEL_9_2,	// Direct3D 9.2   ShaderModel 3
            D3D_FEATURE_LEVEL_9_1,	// Direct3D 9.1   ShaderModel 3
        };

        // デバイスとデバイスコンテキストを作成
        if(FAILED(D3D11CreateDevice(
            nullptr,
            DirectXManager::mDriverType,
            nullptr,
            creationFlags,
            featureLevels,
            _countof(featureLevels),
            D3D11_SDK_VERSION,
            &DirectXManager::mDevice,
            &DirectXManager::mFeatureLevel,
            &DirectXManager::mContext)))
        {
            throw(L"エラー:DirectX11デバイス生成に失敗しました");
        }
    }
    catch(const wchar_t* msg)
    {
        // 失敗時にリソース開放
        DirectXManager::cleanup();

        // デバッグ時にメッセージを出す
        DEBUGBREAK(msg);

        return false;
    }

    return true;
}

// -------------------------------------------------------------------
// スワップチェインの作成
// -------------------------------------------------------------------
bool DirectXManager::createSwapChain(const HWND& hwnd, const UINT& width, const UINT& height)
{
    try
    {
        if(DirectXManager::mSwapChain != nullptr)
        {
            throw(L"エラー:既に初期化されています");
        }

        if(DirectXManager::mDevice == nullptr || DirectXManager::mContext == nullptr)
        {
            throw(L"エラー:デバイスの取得に失敗しました");
        }

        // ウィンドウハンドルを取得
        if(hwnd == nullptr)
        {
            throw(L"エラー:ウィンドウハンドルの取得に失敗しました");
        }

        // スワップチェインの設定
        DXGI_SWAP_CHAIN_DESC scDesc = {};

        // ウィンドウ関連
        scDesc.BufferDesc.Width  = width;  // 画面の幅
        scDesc.BufferDesc.Height = height;  // 画面の高さ
        scDesc.OutputWindow      = hwnd; // ウィンドウハンドル
        scDesc.Windowed          = TRUE; // ウィンドウモード

        // バッファ関連
        scDesc.BufferDesc.Format           = DirectXManager::mBufferFormat;   // フォーマット
        scDesc.BufferDesc.ScanlineOrdering = DXGI_MODE_SCANLINE_ORDER_UNSPECIFIED;
        scDesc.BufferDesc.Scaling          = DXGI_MODE_SCALING_UNSPECIFIED;
        scDesc.BufferUsage                 = DXGI_USAGE_RENDER_TARGET_OUTPUT; // バッファの使用方法
        scDesc.BufferCount                 = 2;                    // バッファ数

        // 固有機能関連
        scDesc.BufferDesc.RefreshRate.Numerator   = 0; // フレームを制御しない
        scDesc.BufferDesc.RefreshRate.Denominator = 1;
        scDesc.SampleDesc.Count                   = 1; // フリップモデルでは表示用バッファを等倍にする
        scDesc.SampleDesc.Quality                 = 0;
        scDesc.SwapEffect                         = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        scDesc.Flags                              = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;

        ComPtr<IDXGIFactory> factory;
        if(FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
        {
            throw(L"エラー:ファクトリクラスの作成に失敗しました");
        }

        // スワップチェインの作成
        if(FAILED(factory->CreateSwapChain(DirectXManager::mDevice.Get(), &scDesc, &DirectXManager::mSwapChain)))
        {
            throw(L"エラー:スワップチェインの作成に失敗しました");
        }
    }
    catch(const wchar_t* msg)
    {
        // 失敗時にリソース開放
        DirectXManager::cleanup();

        // デバッグ時にメッセージを出す
        DEBUGBREAK(msg);

        return false;
    }

    return true;
}

// -------------------------------------------------------------------
// コンスタントバッファの作成
// -------------------------------------------------------------------
bool DirectXManager::createConstantBuffer(void)
{
    try
    {
        if(mConstantBuffer == nullptr)
        {
            if(!createConstantBuffer(mConstantBuffer.GetAddressOf()))
            {
                throw(L"エラー:コンスタントバッファの作成に失敗しました");
            }
        }
    }
    catch(const wchar_t* msg)
    {
        // 失敗時にリソース開放
        DirectXManager::cleanup();

        // デバッグ時にメッセージを出す
        DEBUGBREAK(msg);

        return false;
    }

    return true;
}
// -------------------------------------------------------------------
// サンプラーステートの作成
// -------------------------------------------------------------------
bool DirectXManager::createSamplerState(void)
{
    try
    {
        D3D11_SAMPLER_DESC sampDesc = {};

        // 路面など斜めに見る面でも、奥行き方向の縮小で手前の模様を失わないようにする
        sampDesc.Filter         = D3D11_FILTER_ANISOTROPIC;
        sampDesc.MaxAnisotropy  = (mFeatureLevel >= D3D_FEATURE_LEVEL_9_2) ? 8 : 2;
        sampDesc.AddressU       = D3D11_TEXTURE_ADDRESS_WRAP; // 横方向リピート
        sampDesc.AddressV       = D3D11_TEXTURE_ADDRESS_WRAP; // 縦方向リピート
        sampDesc.AddressW       = D3D11_TEXTURE_ADDRESS_WRAP;
        sampDesc.ComparisonFunc = D3D11_COMPARISON_NEVER;
        sampDesc.MinLOD         = 0;
        sampDesc.MaxLOD         = D3D11_FLOAT32_MAX;

        if(FAILED(mDevice->CreateSamplerState(&sampDesc, &mSamplerState)))
        {
            throw(L"エラー:サンプラーステートの作成に失敗しました");
        }

        // 影の有無にかかわらず比較用のサンプラーを用意する
        D3D11_SAMPLER_DESC sampler = {};
        sampler.Filter         = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
        sampler.AddressU       = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
        sampler.BorderColor[0] = 1.0f;
        sampler.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
        sampler.MaxAnisotropy  = 1;
        if(FAILED(mDevice->CreateSamplerState(&sampler, mShadowSampler.GetAddressOf())))
        {
            throw(L"エラー:影用の比較サンプラーを作成できません");
        }
    }
    catch(const wchar_t* msg)
    {
        // 失敗時にリソース開放
        DirectXManager::cleanup();

        // デバッグ時にメッセージを出す
        DEBUGBREAK(msg);

        return false;
    }

    return true;
}

// -------------------------------------------------------------------
// シェーダーの作成(キャッシュは ObjectManager が持つ)
// -------------------------------------------------------------------
bool DirectXManager::createShader(const WString& hlslPath, const D3D11_INPUT_ELEMENT_DESC* layoutDesc, UINT numElements,
                                  ID3D11VertexShader** outVS, ID3D11PixelShader** outPS, ID3D11InputLayout** outLayout)
{
    if(mDevice == nullptr)
    {
        DEBUGBREAK(L"エラー: DirectXデバイスの取得に失敗しました");
        return false;
    }

    if(layoutDesc == nullptr || numElements == 0)
    {
        DEBUGBREAK(L"エラー: インプットレイアウトの指定が不十分です");
        return false;
    }

    if(hlslPath.empty())
    {
        DEBUGBREAK(L"エラー: シェーダーのファイルパスが指定されていません");
        return false;
    }

    // 頂点シェーダーのコンパイル＆作成
    ComPtr<ID3D10Blob> vsBlob;
    if(FAILED(compileShader(hlslPath, "VS_Main", "vs_5_0", vsBlob.GetAddressOf())))
    {
        DEBUGBREAK(L"エラー: 頂点シェーダーのコンパイルに失敗しました");
        return false;
    }

    ComPtr<ID3D11VertexShader> vs;
    if(FAILED(mDevice->CreateVertexShader(vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), nullptr, vs.GetAddressOf())))
    {
        DEBUGBREAK(L"エラー: 頂点シェーダーの作成に失敗しました");
        return false;
    }

    // ピクセルシェーダーのコンパイル＆作成
    ComPtr<ID3D10Blob> psBlob;
    if(FAILED(compileShader(hlslPath, "PS_Main", "ps_5_0", psBlob.GetAddressOf())))
    {
        DEBUGBREAK(L"エラー: ピクセルシェーダーのコンパイルに失敗しました");
        return false;
    }

    ComPtr<ID3D11PixelShader> ps;
    if(FAILED(mDevice->CreatePixelShader(psBlob->GetBufferPointer(), psBlob->GetBufferSize(), nullptr, ps.GetAddressOf())))
    {
        DEBUGBREAK(L"エラー: ピクセルシェーダーの作成に失敗しました");
        return false;
    }

    // インプットレイアウトの作成
    ComPtr<ID3D11InputLayout> layout;
    if(FAILED(mDevice->CreateInputLayout(layoutDesc, numElements, vsBlob->GetBufferPointer(), vsBlob->GetBufferSize(), layout.GetAddressOf())))
    {
        DEBUGBREAK(L"エラー: インプットレイアウトの作成に失敗しました");
        return false;
    }

    // 全部成功してから出力する(失敗時に中途半端な値を渡さない)
    *outVS = vs.Detach();
    *outPS = ps.Detach();
    *outLayout = layout.Detach();
    return true;
}

// -------------------------------------------------------------------
// 汎用シェーダーコンパイル
// -------------------------------------------------------------------
HRESULT DirectXManager::compileShader(const WString& path, const String& entryPoint, const String& target, ID3D10Blob** blobOut)
{
    DWORD shaderFlags = D3DCOMPILE_ENABLE_STRICTNESS;
#if defined(DEBUG) || defined(_DEBUG)
    shaderFlags |= D3DCOMPILE_DEBUG;
    shaderFlags |= D3DCOMPILE_SKIP_OPTIMIZATION;
#endif

    if(path.empty())
    {
        throw(L"エラー:シェーダーのファイルパスが正しくありません");
    }

    ComPtr<ID3D10Blob> errorBlob;
    HRESULT hr = D3DCompileFromFile(
        path.c_str(),
        nullptr,
        D3D_COMPILE_STANDARD_FILE_INCLUDE,
        entryPoint.c_str(),
        target.c_str(),
        shaderFlags,
        0,
        blobOut,
        errorBlob.GetAddressOf()
    );

    // コンパイルエラーの原因をログに残す
    if(FAILED(hr) && errorBlob)
    {
        const char* error = static_cast<const char*>(errorBlob->GetBufferPointer());
        Utility::outputDebugText(Utility::toDebugText(error).c_str());
    }

    return hr;
}

// -------------------------------------------------------------------
// テクスチャの作成(キャッシュは ObjectManager が持つ)
// -------------------------------------------------------------------
bool DirectXManager::createTexture(const WString& filePath, ID3D11ShaderResourceView** out, UINT maxSize, bool srgb)
{
    if(mDevice == nullptr)
    {
        DEBUGBREAK(L"エラー: DirectXデバイスの取得に失敗しました");
        return false;
    }

    // 縮小表示時のちらつきを抑えるため、対応する画像ではミップマップを生成する
    HRESULT hr = CreateWICTextureFromFileEx(
        mDevice.Get(), mContext.Get(),
        filePath.c_str(), maxSize, D3D11_USAGE_DEFAULT, D3D11_BIND_SHADER_RESOURCE, 0, 0,
        srgb ? WIC_LOADER_FORCE_SRGB : WIC_LOADER_IGNORE_SRGB, nullptr, out
    );

    if(FAILED(hr))
    {
        DUMP(L"テクスチャ: %ls (HRESULT: 0x%08X)", filePath.c_str(), static_cast<UINT>(hr));
        DEBUGBREAK(L"テクスチャのロードに失敗しました");
        return false;
    }

    return true;
}

// -------------------------------------------------------------------
// 4列 x 3行のクロス画像からキューブマップを作成する。
// 面の順番は +X, -X, +Y, -Y, +Z, -Z。
// -------------------------------------------------------------------
bool DirectXManager::createCubeTexture(const WString& filePath, ID3D11ShaderResourceView** out)
{
    if(!mDevice || !out || filePath.empty()) return false;

    *out = nullptr;

    ComPtr<IWICImagingFactory> factory;
    if(FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
       IID_PPV_ARGS(factory.GetAddressOf())))) return false;

    ComPtr<IWICBitmapDecoder> decoder;
    if(FAILED(factory->CreateDecoderFromFilename(filePath.c_str(), nullptr, GENERIC_READ,
       WICDecodeMetadataCacheOnLoad,
       decoder.GetAddressOf()))) return false;

    ComPtr<IWICBitmapFrameDecode> frame;
    if(FAILED(decoder->GetFrame(0, frame.GetAddressOf()))) return false;

    UINT width  = 0;
    UINT height = 0;
    if(FAILED(frame->GetSize(&width, &height))) return false;

    // 4x3の正方形タイルで構成されたクロス画像のみ対応。
    if(width == 0 || height == 0 || width % 4 != 0 || height % 3 != 0 ||
       width / 4 != height / 3) return false;

    const UINT faceSize   = width / 4;
    const UINT stride     = width * 4;
    const UINT imageBytes = stride * height;

    ComPtr<IWICFormatConverter> converter;
    if(FAILED(factory->CreateFormatConverter(converter.GetAddressOf()))) return false;
    if(FAILED(converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA,
       WICBitmapDitherTypeNone, nullptr, 0.0,
       WICBitmapPaletteTypeCustom))) return false;

    std::vector<BYTE> source(imageBytes);
    if(FAILED(converter->CopyPixels(nullptr, stride, imageBytes, source.data()))) return false;

    const POINT faceOffsets[6] =
    {
        {2, 1},{0, 1},{1, 0},{1, 2},{1, 1},{3, 1}
    };

    const UINT faceStride = faceSize * 4;
    const UINT faceBytes  = faceStride * faceSize;
    std::array<std::vector<BYTE>, 6> faces;

    for(UINT face = 0; face < 6; ++face)
    {
        faces[face].resize(faceBytes);

        for(UINT y = 0; y < faceSize; ++y)
        {
            const UINT sx = static_cast<UINT>(faceOffsets[face].x) * faceSize;
            const UINT sy = static_cast<UINT>(faceOffsets[face].y) * faceSize + y;

            const BYTE* src = source.data() + sy * stride + sx * 4;
            BYTE* dst       = faces[face].data() + y * faceStride;
            memcpy(dst, src, faceStride);
        }
    }

    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width            = faceSize;
    desc.Height           = faceSize;
    desc.MipLevels        = 1;
    desc.ArraySize        = 6;
    desc.Format           = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    desc.SampleDesc.Count = 1;
    desc.Usage            = D3D11_USAGE_DEFAULT;
    desc.BindFlags        = D3D11_BIND_SHADER_RESOURCE;
    desc.MiscFlags        = D3D11_RESOURCE_MISC_TEXTURECUBE;

    D3D11_SUBRESOURCE_DATA initData[6] = {};
    for(UINT face = 0; face < 6; ++face)
    {
        initData[face].pSysMem          = faces[face].data();
        initData[face].SysMemPitch      = faceStride;
        initData[face].SysMemSlicePitch = faceBytes;
    }

    ComPtr<ID3D11Texture2D> cubeTexture;
    if(FAILED(mDevice->CreateTexture2D(&desc, initData, cubeTexture.GetAddressOf()))) return false;

    D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc = {};
    viewDesc.Format                      = desc.Format;
    viewDesc.ViewDimension               = D3D11_SRV_DIMENSION_TEXTURECUBE;
    viewDesc.TextureCube.MostDetailedMip = 0;
    viewDesc.TextureCube.MipLevels       = 1;

    ComPtr<ID3D11ShaderResourceView> view;
    if(FAILED(mDevice->CreateShaderResourceView(cubeTexture.Get(), &viewDesc,
       view.GetAddressOf()))) return false;

    *out = view.Detach();
    return true;
}

// -------------------------------------------------------------------
// バッファの作成
// -------------------------------------------------------------------
bool DirectXManager::createBuffer(const void* data, UINT byteWidth, UINT bindFlags, ID3D11Buffer** out)
{
    if(mDevice == nullptr)
    {
        DEBUGBREAK(L"エラー: DirectXデバイスの取得に失敗しました");
        return false;
    }

    D3D11_BUFFER_DESC desc = {};
    desc.Usage     = D3D11_USAGE_DEFAULT;
    desc.ByteWidth = byteWidth;
    desc.BindFlags = bindFlags;

    D3D11_SUBRESOURCE_DATA init = {};
    init.pSysMem = data;

    return SUCCEEDED(mDevice->CreateBuffer(&desc, data ? &init : nullptr, out));
}

// -------------------------------------------------------------------
// 定数バッファの作成
// -------------------------------------------------------------------
bool DirectXManager::createConstantBuffer(ID3D11Buffer** out)
{
    return createBuffer(nullptr, sizeof(CONSTANT_BUFFER), D3D11_BIND_CONSTANT_BUFFER, out);
}

// -------------------------------------------------------------------
// バックバッファの内容を画面に表示する
// -------------------------------------------------------------------
void DirectXManager::present(void)
{
    mSwapChain->Present(1, 0);
}

// -------------------------------------------------------------------
// デバイスポインタを返す
// -------------------------------------------------------------------
ComPtr<ID3D11Device> DirectXManager::getDevice(void)
{
    return DirectXManager::mDevice;
}

// -------------------------------------------------------------------
// デバイスコンテキストポインタを返す
// -------------------------------------------------------------------
ComPtr<ID3D11DeviceContext> DirectXManager::getContext(void)
{
    return DirectXManager::mContext;
}

// -------------------------------------------------------------------
// スワップチェインポインタを返す
// -------------------------------------------------------------------
ComPtr<IDXGISwapChain> DirectXManager::getSwapChain(void)
{
    return DirectXManager::mSwapChain;
}

// -------------------------------------------------------------------
// コンスタントバッファポインタを返す
// -------------------------------------------------------------------
ComPtr<ID3D11Buffer> DirectXManager::getConstantBuffer(void)
{
    return DirectXManager::mConstantBuffer;
}
// -------------------------------------------------------------------
// サンプラーステートのポインタを返す
// -------------------------------------------------------------------
ComPtr<ID3D11SamplerState> DirectXManager::getSamplerState(void)
{
    return DirectXManager::mSamplerState;
}

// -------------------------------------------------------------------
// サンプラーの設定(s0: テクスチャ、s1: 影の比較)
// -------------------------------------------------------------------
void DirectXManager::bindSceneSamplers(ID3D11DeviceContext* context)
{
    ID3D11SamplerState* samplers[] = {mSamplerState.Get(), mShadowSampler.Get()};
    context->PSSetSamplers(0, 2, samplers);
}
