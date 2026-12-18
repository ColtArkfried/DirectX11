#include "../Utility.h"
#include "../Device.h"
#include "../Scene.h"
#include "../Control.h"
#include "../Display.h"

namespace
{
    Display::RenderSettings renderSettings;
    RenderContext mainContext;
    bool reflectionDrawn = false; // 今フレームの反射用データの有無

    ShadowMap shadowMap;
    ShadowMap nearShadowMap;
    ShadowMap flashlightMap;
    DepthMap cameraDepth;
    std::vector<Model*> drawModels; // 描画順に並べたモデル
}

// -------------------------------------------------------------------
// 描画設定と描画結果の取得
// -------------------------------------------------------------------
Display::RenderSettings& SceneRenderer::getRenderSettings(void) { return renderSettings; }
bool SceneRenderer::hasReflections(void) { return reflectionDrawn; }
uint64_t SceneRenderer::getTriangleCount(void) { return mainContext.triangles; }

// -------------------------------------------------------------------
// 描画
// -------------------------------------------------------------------
void SceneRenderer::drawAll(void)
{
    mainContext          = {};
    reflectionDrawn      = false;
    Model::enableCulling = renderSettings.culling;

    ComPtr<ID3D11DeviceContext> context = DirectXManager::getContext();

    if(context == nullptr)
    {
        return;
    }

    const Camera* camera = ObjectManager::getMainCamera();
    if(!camera) return;

    const auto& lights   = ObjectManager::getLights();
    const auto& skyboxes = ObjectManager::getSkyboxes();

    // 半透明モデルを奥から描画する。更新順は変えない
    drawModels               = ObjectManager::getModels();
    const XMFLOAT3 cameraPos = camera->getPosition();

    // カメラからの距離の二乗(sqrtを省いて高速化)
    auto distanceSq = [&cameraPos](const BaseObject* obj)
    {
        const XMFLOAT3 p = obj->getPosition();
        const float dx   = p.x - cameraPos.x;
        const float dy   = p.y - cameraPos.y;
        const float dz   = p.z - cameraPos.z;
        return dx * dx + dy * dy + dz * dz;
    };

    // 遠い順(降順)にソート
    std::sort(drawModels.begin(), drawModels.end(), [&distanceSq](const Model* a, const Model* b)
    {
        return distanceSq(a) > distanceSq(b);
    });

    // 描画ループに入る前に、RenderContextを組み立てる
    mainContext.pContext         = context.Get();
    mainContext.viewMatrix       = camera->getViewMatrix();       // メインカメラのView行列
    mainContext.projectionMatrix = camera->getProjectionMatrix(); // メインカメラのProj行列

    // 霧があるときは無限遠を背景色で表現する
    if(camera->getSettings().fogDensity == 0.0f)
    {
        mainContext.skyColor = camera->getSettings().skyColor();
        for(Skybox* skybox : skyboxes)
        {
            if(skybox->getProcessFlag() && !skybox->getDeleteFlag()) skybox->draw(mainContext);
        }
    }

    // 天球には照明を適用せず、モデルの描画前に一度だけ光源を設定する
    LightBuffer::ShadowLight shadow;

    if(drawModels.empty())
    {
        EffectSystem::draw(mainContext);
        return;
    }

    D3D11_VIEWPORT viewport = {};
    UINT count              = 1;
    context->RSGetViewports(&count, &viewport);
    if(!count || viewport.Width < 1 || viewport.Height < 1) return;

    // メイン画面と同じ画角で環境遮蔽用の深度を生成する
    const bool useAO = cameraDepth.render(mainContext, drawModels,
        static_cast<UINT>(viewport.Width), static_cast<UINT>(viewport.Height), 6);
    if(!LightBuffer::bind(context.Get(), lights, *camera, shadow, useAO, EffectSystem::getFlashes())) return;

    // シャドウマップの描画(広域、近距離、懐中電灯)
    shadowMap.render(context.Get(), drawModels, *camera, shadow, ShadowMap::Range::Wide);
    nearShadowMap.render(context.Get(), drawModels, *camera, shadow, ShadowMap::Range::Near);
    flashlightMap.renderFlashlight(context.Get(), drawModels, *camera);

    // 霧で背景を隠す場合も環境光は維持する
    ID3D11ShaderResourceView* emptyEnvironment[2] = {};
    context->PSSetShaderResources(7, 2, emptyEnvironment);

    for(Skybox* skybox : skyboxes)
    {
        if(skybox->getProcessFlag() && !skybox->getDeleteFlag()) skybox->bindEnvironment(context.Get());
    }

    if(renderSettings.ssr) ScreenReflections::begin(context.Get());

    // ソート済みの3Dモデルを描画
    for(size_t i = 0; i < drawModels.size(); ++i)
    {
        Model* model = drawModels[i];
        if(model->getProcessFlag() && !model->getDeleteFlag())
        {
            model->draw(mainContext);
        }
    }

    // エフェクトが反射用の出力に混ざらないようにする
    if(renderSettings.ssr)
    {
        ScreenReflections::end(context.Get());
        reflectionDrawn = true;
    }

    EffectSystem::draw(mainContext);
}

// -------------------------------------------------------------------
// 描画リソースの解放
// -------------------------------------------------------------------
void SceneRenderer::cleanup(void)
{
    renderSettings  = {};
    mainContext     = {};
    reflectionDrawn = false;

    ScreenReflections::cleanup();
    LightBuffer::cleanup();

    drawModels.clear();
    cameraDepth    = {};
    flashlightMap  = {};
    shadowMap      = {};
    nearShadowMap  = {};
}
