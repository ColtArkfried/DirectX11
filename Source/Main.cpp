#include "Build.h"
#include <algorithm>
#include "Common.h"
#include "Utility.h"
#include "Display.h"
#include "Display/FrameOverlay.h"
#include "Device.h"
#include "Scene.h"

// ------------------------------------------------------------------
// メイン
int main(int argc, char* argv[])
{
    DUMP(L"=============================== START ===============================");

    // メモリーリークの監視(NEWで確保したメモリーのみ有効)
    LEAKCHECK();

    // シーン内の生成順に依存せず、WICで画像を読み込めるようにする
    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    if(FAILED(comResult) && comResult != RPC_E_CHANGED_MODE)
    {
        DEBUGBREAK(L"エラー:COMの初期化に失敗しました");
        return EXIT_FAILURE;
    }

    // 画面の初期化とセットアップ
    Window::setup(WindowSize(1280,720));
    RenderTarget mainTarget;
    if(!DirectXManager::setup(Window::getHandle(), Window::getWidth(), Window::getHeight()) ||
       !mainTarget.setupBackBuffer(DirectXManager::getSwapChain().Get()))
    {
        DUMP(L"エラー:描画環境の初期化に失敗しました");
        DirectXManager::cleanup();
        Window::cleanup();
        if(SUCCEEDED(comResult))
        {
            CoUninitialize();
        }
        return EXIT_FAILURE;
    }

    // シーンに置けるオブジェクトの種類を登録(JSONの "type" に書く名前)
    SceneBuilder::registerType<Camera>(L"Camera");
    SceneBuilder::registerLight(L"DirectionalLight", LightType::eDirectional);
    SceneBuilder::registerLight(L"PointLight", LightType::ePoint);
    SceneBuilder::registerType<Skybox>(L"Skybox");
    SceneBuilder::registerModel<NormalMapModel>(L"NormalMapModel");
    SceneBuilder::registerModel<TextureModel>(L"TextureModel");

    SceneBuilder::registerModel<PrimitiveModel>(L"PrimitiveModel");

    // 起動引数に応じたテストシーンを読み込む
    const bool city = argc > 1 && String(argv[1]) == "--city";
    const bool demo = argc > 1 && String(argv[1]) == "--effects";
    const bool primitives = argc > 1 && String(argv[1]) == "--primitives";
    const bool sceneLoaded = SceneBuilder::load(primitives ? L"Data/Json/Primitives.json" :
        demo ? L"Data/Json/Effects.json" :
        city ? L"Data/Json/FogCity.json" : L"Data/Json/Layout.json");
    TextureModel* movingTower = nullptr;
    float elapsed = 0.0f;

    FrameOverlay overlay;
    if(!overlay.setup(DirectXManager::getSwapChain().Get()))
    {
        DUMP(L"計測値の表示を初期化できませんでした");
    }

    // メインループ
    MSG msg = {0};
    while(sceneLoaded && WM_QUIT != msg.message)
    {
        if(PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        else
        {
            FrameController::beginFrame(60.0f);

            Input::update();

            // デモでは塔を生成し、接触させた後に破棄する
            if(demo)
            {
                if(!movingTower && elapsed == 0.0f)
                {
                    movingTower = ObjectManager::createModel<TextureModel>(L"tower");
                    if(movingTower)
                    {
                        movingTower->setScale(0.016f, 0.016f, 0.016f);
                        movingTower->setEffects({.spawn = true, .destroy = true, .radius = 0.5f});
                    }
                }
                elapsed += FrameController::getDeltaTime();
                if(movingTower)
                {
                    const float travel = std::clamp(elapsed - 0.4f, 0.0f, 2.05f);
                    movingTower->setPosition(-2.5f + travel, 0.0f, 0.0f);
                    if(elapsed >= 3.5f)
                    {
                        movingTower->deleteObject();
                        movingTower = nullptr;
                    }
                }
                if(elapsed >= 5.0f) elapsed = 0.0f;
            }

            // 検証シーンでは画面中央に向けて球を一つ飛ばす
            if(!city && !demo && (Input::isMouseTrigger(MouseButton::eLeft) || Input::isKeyTrigger(VK_SPACE)))
            {
                if(const Camera* camera = ObjectManager::getMainCamera())
                {
                    PrimitiveModel::launchSphere(camera->getPosition(), camera->getForward());
                }
            }

            ObjectManager::updateAll();

            // シーンの描画結果をバックバッファに確定してから表示する
            const Camera* camera = ObjectManager::getMainCamera();
            const XMFLOAT3 background = camera && camera->getSettings().fogDensity > 0.0f
                ? camera->getSettings().fogColor : XMFLOAT3(0.2f, 0.2f, 0.2f);
            const float clearColor[4] = {background.x, background.y, background.z, 1.0f};
            mainTarget.begin(clearColor);
            const uint64_t triangles = ObjectManager::drawAll();
            mainTarget.end();
            if(camera) overlay.draw(FrameController::getCurrentFps(), triangles, camera->getPosition());
            DirectXManager::present();

            FrameController::endFrame();
        }
    }

    // 終了処理
    overlay = {};
    ObjectManager::cleanupAll();
    mainTarget.cleanup();
    Window::cleanup();
    DirectXManager::cleanup();

    // このスレッドで初期化に成功した分だけ解放する
    if(SUCCEEDED(comResult))
    {
        CoUninitialize();
    }

    return sceneLoaded ? EXIT_SUCCESS : EXIT_FAILURE;
}
