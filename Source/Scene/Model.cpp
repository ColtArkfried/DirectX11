#include <stdexcept>
#include "../Common.h"
#include "../Utility.h"
#include "../Display.h"
#include "../Device.h"
#include "../Scene.h"
#include "../Control.h"
#include <cmath>
using Device::DirectXManager;

// -------------------------------------------------------------------
// コンストラクタ
// -------------------------------------------------------------------
Model::Model(void)
{
    // 行列初期化
    mWorldMatrix = XMMatrixIdentity();

    // モデルとして設定
    setType(ObjectType::eModel);
    EffectSystem::track(this);
}

// -------------------------------------------------------------------
// デストラクタ
// -------------------------------------------------------------------
Model::~Model(void)
{
    // 接触履歴とエフェクトの対象から外す
    CollisionSystem::forget(this);
    EffectSystem::forget(this);
}

// -------------------------------------------------------------------
// モデル用定数バッファの作成(attach後に呼び出す)
// -------------------------------------------------------------------
void Model::setup(void)
{
    if(!DirectXManager::createConstantBuffer(mConstantBuffer.ReleaseAndGetAddressOf()))
    {
        throw std::runtime_error("エラー:定数バッファの作成に失敗しました");
    }
}

// -------------------------------------------------------------------
// モデルの更新
// -------------------------------------------------------------------
void Model::update(void)
{
    updateWorldMatrix();
}

// -------------------------------------------------------------------
// モデルの終了処理
// -------------------------------------------------------------------
void Model::cleanup(void)
{
    // 未使用リソースの判定前に共有リソースの参照を外す
    mMeshes.reset();
    mShader.reset();
    mConstantBuffer.Reset();
    mBoneBuffer.Reset();
}

// -------------------------------------------------------------------
// 回転角の設定と回転行列、逆回転行列の更新
// -------------------------------------------------------------------
void Model::setRotation(const XMFLOAT3& rot)
{
    if(rot.x == mRotation.x && rot.y == mRotation.y && rot.z == mRotation.z) return;

    mRotation    = rot;
    mIsDirty     = true;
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
            const auto [s, c]    = Utility::sinCosDegrees(degrees);
            const XMVECTOR right = XMVectorSet(c, 0.0f, -s, 0.0f);
            mInverseRotation = Utility::inverseRotationFromAxes(right, g_XMIdentityR1);
            mRotationMatrix  = XMMatrixTranspose(mInverseRotation);
            return;
        }
    }

    mRotationMatrix  = XMMatrixRotationRollPitchYaw(rot.x, rot.y, rot.z);
    mInverseRotation = Utility::inverseRotation(mRotationMatrix);
}

// -------------------------------------------------------------------
// ワールド行列の更新
// -------------------------------------------------------------------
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

// -------------------------------------------------------------------
// メッシュの描画
// -------------------------------------------------------------------
void Model::drawMeshes(const RenderContext& rc, bool depthOnly)
{
    if(!mMeshes || !mShader || !mConstantBuffer) return;

    ID3D11DeviceContext* context = rc.pContext;
    if(!context) return;

    // 各パスのクリップ範囲 -w≦x,y≦w、0≦z≦w をローカル空間の平面に変換する
    // 逆行列を使わないので厚さゼロの床や平行投影のシャドウマップにも対応できる
    XMVECTOR planes[6];
    if(enableCulling)
    {
        const XMMATRIX clip = XMMatrixTranspose(mWorldMatrix * rc.viewMatrix * rc.projectionMatrix);
        planes[0] = clip.r[3] + clip.r[0];
        planes[1] = clip.r[3] - clip.r[0];
        planes[2] = clip.r[3] + clip.r[1];
        planes[3] = clip.r[3] - clip.r[1];
        planes[4] = clip.r[2];
        planes[5] = clip.r[3] - clip.r[2];
    }

    // メッシュ単位の視錐台判定
    const auto outside = [&](const MESH_RESOURCE& mesh)
    {
        const XMVECTOR center  = XMVectorSetW(XMLoadFloat3(&mesh.bounds.Center), 1.0f);
        const XMVECTOR extents = XMLoadFloat3(&mesh.bounds.Extents);

        for(const auto& plane : planes)
        {
            const XMVECTOR distance = XMVector4Dot(center, plane);
            const XMVECTOR radius   = XMVector3Dot(extents, XMVectorAbs(plane));
            if(XMVectorGetX(distance + radius) < -0.00001f) return true;
        }

        return false;
    };

    // すべて視野外なら定数バッファの転送やシェーダー設定も省く
    auto first = mMeshes->begin();
    if(enableCulling)
    {
        while(first != mMeshes->end() && outside(*first)) ++first;
    }

    if(first == mMeshes->end()) return;

    // 深度だけを描く場合は色の計算に使う設定を省く
    if(!depthOnly)
    {
        DirectXManager::bindSceneSamplers(context);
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
    cbData.baseColor   = mBaseColor;
    cbData.surface     = mSurface;
    cbData.normalScale = {normalScale(mScale.x), normalScale(mScale.y), normalScale(mScale.z), 0.0f};

    context->UpdateSubresource(mConstantBuffer.Get(), 0, nullptr, &cbData, 0, 0);
    context->VSSetConstantBuffers(0, 1, mConstantBuffer.GetAddressOf());
    if(!depthOnly) context->PSSetConstantBuffers(0, 1, mConstantBuffer.GetAddressOf());
    if(mBoneBuffer) context->VSSetConstantBuffers(1, 1, mBoneBuffer.GetAddressOf());

    constexpr UINT MASK_SLOT            = 13;
    ID3D11ShaderResourceView* boundMask = nullptr;
    const UINT offset                   = 0;

    for(auto it = first; it != mMeshes->end(); ++it)
    {
        const auto& mesh = *it;
        if(enableCulling && it != first && outside(mesh)) continue;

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

            // マテリアル差し替え時も直前のメッシュのマスクを残さない
            const auto& mask = mesh.pMaterial->maskMap;
            auto* view       = mask ? mask->pView.Get() : nullptr;
            if(view != boundMask)
            {
                boundMask = view;
                context->PSSetShaderResources(MASK_SLOT, 1, &boundMask);
            }
        }

        // 描画実行
        context->DrawIndexed(mesh.indexCount, 0, 0);
        if(!depthOnly) rc.triangles += mesh.indexCount / 3;
    }

    if(boundMask)
    {
        boundMask = nullptr;
        context->PSSetShaderResources(MASK_SLOT, 1, &boundMask);
    }
}
