#include <stdexcept>
#include "../Common.h"
#include "../Utility.h"
#include "../Device/DirectXManager.h"
#include "ParallaxModel.h"
using namespace Scene;
using Device::DirectXManager;

//-------------------------------------------------------------------
// *コンストラクタ・デストラクタ
ParallaxModel::ParallaxModel(void)
{
}

ParallaxModel::~ParallaxModel(void)
{
}

// ObjectManager::createObject が attach() の後に呼ぶ
void ParallaxModel::setup(void)
{
    // 共通部分(WVP用の定数バッファ)
    Model::setup();

    ComPtr<ID3D11Device> device = DirectXManager::getDevice();
    if(device == nullptr)
    {
        throw std::runtime_error("エラー:DirectXデバイスの取得に失敗しました");
    }

    D3D11_BUFFER_DESC cbd = {};
    cbd.Usage = D3D11_USAGE_DEFAULT;
    cbd.ByteWidth = sizeof(PARAMS);
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if(FAILED(device->CreateBuffer(&cbd, nullptr, mParamBuffer.ReleaseAndGetAddressOf())))
    {
        throw std::runtime_error("エラー:視差パラメータの定数バッファの作成に失敗しました");
    }

    mParamsDirty = true;
}

void ParallaxModel::cleanup(void)
{
    mParamBuffer.Reset();
    Model::cleanup();
}

//-------------------------------------------------------------------
// パラメータ
void ParallaxModel::setHeightScale(float scale)
{
    mParams.heightScale = (scale < 0.0f) ? 0.0f : scale;
    mParamsDirty = true;
}

void ParallaxModel::setLayerRange(float minLayers, float maxLayers)
{
    // シェーダーのループ上限(MAX_LAYER_LIMIT = 64)に合わせる
    auto clamp = [](float v) { return (v < 1.0f) ? 1.0f : ((v > 64.0f) ? 64.0f : v); };

    minLayers = clamp(minLayers);
    maxLayers = clamp(maxLayers);
    if(minLayers > maxLayers) std::swap(minLayers, maxLayers);

    mParams.minLayers = minLayers;
    mParams.maxLayers = maxLayers;
    mParamsDirty = true;
}

//-------------------------------------------------------------------
// 描画
void ParallaxModel::draw(const RenderContext& rc)
{
    ID3D11DeviceContext* context = rc.pContext;
    if(!context || !mParamBuffer) return;

    // 値が変わった時だけ転送し、ピクセルシェーダーの b1 にセットする
    if(mParamsDirty)
    {
        context->UpdateSubresource(mParamBuffer.Get(), 0, nullptr, &mParams, 0, 0);
        mParamsDirty = false;
    }
    context->PSSetConstantBuffers(1, 1, mParamBuffer.GetAddressOf());

    // シェーダー・WVP・全メッシュの描画は Model が行う
    drawMeshes(rc);
}
