#include "../Common.h"
#include "../Utility.h"
#include "../Display.h"
#include "../Device/DirectXManager.h"
#include "Model.h"
#include <cmath>
using namespace Scene;
using Device::DirectXManager;

//-------------------------------------------------------------------
// コンストラクタ・デストラクタ
Model::Model(void)
{
    // 行列初期化
    mWorldMatrix = XMMatrixIdentity();

    // モデルとして設定
    setType(ObjectType::eModel);
}

Model::~Model(void)
{

}

// ObjectManager::createModel が attach() の後に呼ぶ
void Model::setup(void)
{
    if(!DirectXManager::createConstantBuffer(mConstantBuffer.ReleaseAndGetAddressOf()))
    {
        DEBUGBREAK(L"エラー:定数バッファの作成に失敗しました");
    }
}

void Model::update(void)
{
    updateWorldMatrix();
}

// ObjectManager::recycle から呼ばれる。ここで参照を手放さないと、
// ObjectManager::releaseUnusedResources で「使用中」と判定されて解放されない
void Model::cleanup(void)
{
    mMeshes.reset();
    mShader.reset();
    mConstantBuffer.Reset();
}

// 描画や衝突判定の順序に依存しないよう、角度が変わった時点で両方向の回転を確定する
void Model::setRotation(const XMFLOAT3& rot)
{
    if(rot.x == mRotation.x && rot.y == mRotation.y && rot.z == mRotation.z) return;
    mRotation = rot;
    mIsDirty = true;
    mHasRotation = rot.x != 0.0f || rot.y != 0.0f || rot.z != 0.0f;
    if(!mHasRotation)
    {
        mRotationMatrix = mInverseRotation = XMMatrixIdentity();
        return;
    }

    // Y軸単独で整数度から復元できる場合だけ対応表を使い、小数角度は丸めない
    if(rot.x == 0.0f && rot.z == 0.0f && std::abs(rot.y) <= XM_2PI)
    {
        const int degrees = static_cast<int>(std::round(XMConvertToDegrees(rot.y)));
        if(XMConvertToRadians(static_cast<float>(degrees)) == rot.y)
        {
            const auto [s, c] = Utility::sinCosDegrees(degrees);
            const XMVECTOR right = XMVectorSet(c, 0.0f, -s, 0.0f);
            mInverseRotation = Utility::inverseRotationFromAxes(right, g_XMIdentityR1);
            mRotationMatrix = XMMatrixTranspose(mInverseRotation);
            return;
        }
    }

    mRotationMatrix = XMMatrixRotationRollPitchYaw(rot.x, rot.y, rot.z);
    mInverseRotation = XMMatrixTranspose(mRotationMatrix);
}

void Model::updateWorldMatrix(void)
{
    // 値に変更があった時だけ行列を計算する
    if(mIsDirty)
    {
        XMMATRIX scale = XMMatrixScaling(mScale.x, mScale.y, mScale.z);
        if(mHasRotation) scale = scale * mRotationMatrix;
        XMMATRIX translate = XMMatrixTranslation(mPosition.x, mPosition.y, mPosition.z);

        // SRT順（Scale -> Rotate -> Translation）で掛け合わせ
        mWorldMatrix = scale * translate;

        mIsDirty = false;
    }
}

void Model::drawMeshes(const RenderContext& rc, bool depthOnly)
{
    if(!mMeshes || !mShader || !mConstantBuffer) return;

    ID3D11DeviceContext* context = rc.pContext;
    if(!context) return;

    if(!depthOnly)
    {
        ComPtr<ID3D11SamplerState> sampler = DirectXManager::getSamplerState();
        context->PSSetSamplers(0, 1, sampler.GetAddressOf());
    }

    // シェーダーをバインド
    context->VSSetShader(mShader->pVS.Get(), nullptr, 0);
    context->PSSetShader(depthOnly ? nullptr : mShader->pPS.Get(), nullptr, 0);
    context->IASetInputLayout(mShader->pLayout.Get());

    // トポロジーを設定
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    // 各行列を転置して定数バッファへ転送
    DirectXManager::CONSTANT_BUFFER cbData = {};
    XMStoreFloat4x4(&cbData.world, XMMatrixTranspose(mWorldMatrix));
    XMStoreFloat4x4(&cbData.view, XMMatrixTranspose(rc.viewMatrix));
    XMStoreFloat4x4(&cbData.projection, XMMatrixTranspose(rc.projectionMatrix));

    // 法線には逆転置行列を適用する。world の拡縮を逆数にするため、各軸で二乗分を補正する
    const auto normalScale = [](float scale)
    {
        return scale != 0.0f ? 1.0f / (scale * scale) : 0.0f;
    };
    cbData.normalScale = {normalScale(mScale.x), normalScale(mScale.y), normalScale(mScale.z), 0.0f};

    context->UpdateSubresource(mConstantBuffer.Get(), 0, nullptr, &cbData, 0, 0);
    context->VSSetConstantBuffers(0, 1, mConstantBuffer.GetAddressOf());

    const UINT offset = 0;
    for(const MESH_RESOURCE& mesh : *mMeshes)
    {
        // 頂点バッファとインデックスバッファをセット
        UINT stride = mesh.stride;
        context->IASetVertexBuffers(0, 1, mesh.pVertex.GetAddressOf(), &stride, &offset);
        context->IASetIndexBuffer(mesh.pIndex.Get(), DXGI_FORMAT_R32_UINT, 0);

        if(!depthOnly)
        {
            // テクスチャをスロット0〜に一括セット(マテリアルに無いスロットは nullptr)
            ID3D11ShaderResourceView* views[TEX_MAX] = {};
            for(int t = 0; t < TEX_MAX; ++t)
            {
                const TexturePtr& tex = mesh.pMaterial->pTextures[t];
                views[t] = tex ? tex->pView.Get() : nullptr;
            }
            context->PSSetShaderResources(0, TEX_MAX, views);
        }

        // 描画実行
        context->DrawIndexed(mesh.indexCount, 0, 0);
        if(!depthOnly) rc.triangles += mesh.indexCount / 3;
    }
}
