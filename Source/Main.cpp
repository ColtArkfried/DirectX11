#include "Build.h"
#include <algorithm>
#include "Common.h"
#include "Utility.h"
#include "Display.h"
#include "Display/FrameOverlay.h"
#include "Display/Bloom.h"
#include "Display/ScreenReflections.h"
#include "Device.h"
#include "Scene.h"
#include "Scene/CharacterController.h"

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
    Bloom bloom;
    const bool deviceReady = DirectXManager::setup(Window::getHandle(), Window::getWidth(), Window::getHeight());
    const bool bloomReady = deviceReady && bloom.setup(DirectXManager::getSwapChain().Get(), mainTarget);
    if(!deviceReady || (!bloomReady && !mainTarget.setupBackBuffer(DirectXManager::getSwapChain().Get())))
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

    ScreenReflections reflections;
    const bool reflectionReady = bloomReady && reflections.setup(mainTarget);
    RenderSettings settings;
    settings.bloom = bloomReady;
    settings.ssr = reflectionReady;
    if(!reflectionReady)
    {
        reflections = {};
        DUMP(L"SSRを初期化できないため環境マップのみ使用します");
    }

    // シーンに置けるオブジェクトの種類を登録(JSONの "type" に書く名前)
    SceneBuilder::registerType<Camera>(L"Camera");
    SceneBuilder::registerLight(L"DirectionalLight", LightType::eDirectional);
    SceneBuilder::registerLight(L"PointLight", LightType::ePoint);
    SceneBuilder::registerType<Skybox>(L"Skybox");
    SceneBuilder::registerModel<NormalMapModel>(L"NormalMapModel");
    SceneBuilder::registerModel<TextureModel>(L"TextureModel");

    SceneBuilder::registerCharacter();
    SceneBuilder::registerModel<PrimitiveModel>(L"PrimitiveModel");

    // 引数がなければ Layout.json の起動設定を使う
    const auto hasOption = [&](const char* option)
    {
        for(int i = 1; i < argc; ++i)
        {
            if(String(argv[i]) == option) return true;
        }
        return false;
    };
    StartupSettings startup;
    if(argc > 1)
    {
        if(hasOption("--city")) startup.scene = "city";
        else if(hasOption("--effects")) startup.scene = "effects";
        else if(hasOption("--primitives")) startup.scene = "primitives";
        else startup.scene = "layout";
        startup.character = hasOption("--character");
    }
    bool sceneLoaded = SceneBuilder::loadStartup(startup);
    const bool city = startup.scene == "city";
    const bool demo = startup.scene == "effects";
    const bool useFallback = startup.character && (city || startup.scene == "layout");
    CharacterController controller;
    if(sceneLoaded) sceneLoaded = controller.setup(city, startup.characterShader, useFallback);
    TextureModel* movingTower = nullptr;
    float elapsed = 0.0f;

    if(!bloomReady)
    {
        DUMP(L"ブルームの初期化に失敗したため通常描画を使用します");
        bloom = {};
    }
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

            // 描画負荷と見た目の比較用
            if(bloomReady && Input::isKeyTrigger(VK_F2)) settings.bloom = !settings.bloom;
            if(reflectionReady && Input::isKeyTrigger(VK_F4)) settings.ssr = !settings.ssr;
            if(Input::isKeyTrigger(VK_F3)) settings.culling = !settings.culling;
            const bool panelClick = overlay.update(settings, ObjectManager::getMainCamera(), bloomReady, reflectionReady);
            Model::enableCulling = settings.culling;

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

            // プログラムからの指示は controller.submit() で更新前に渡す。自由視点でも全員を更新する
            controller.update();

            // 検証シーンでは画面中央に向けて球を一つ飛ばす
            if(!controller.isActive() && !city && !demo && ((!panelClick && Input::isMouseTrigger(MouseButton::eLeft)) || Input::isKeyTrigger(VK_SPACE)))
            {
                if(const Camera* camera = ObjectManager::getMainCamera())
                {
                    PrimitiveModel::launchSphere(camera->getPosition(), camera->getForward());
                }
            }

            ObjectManager::updateAll();

            // シーンの描画結果をバックバッファに確定してから表示する
            const Camera* camera = ObjectManager::getMainCamera();
            const XMFLOAT3 background = camera ? camera->getSettings().backgroundColor() : XMFLOAT3(0.2f, 0.2f, 0.2f);
            const float clearColor[4] = {background.x, background.y, background.z, 1.0f};
            mainTarget.begin(clearColor);
            const auto* ssr = settings.ssr && camera && !ObjectManager::getModels().empty() ? &reflections : nullptr;
            const uint64_t triangles = ObjectManager::drawAll(ssr);
            mainTarget.end();
            if(bloomReady) bloom.composite(settings.bloom, ssr);
            if(camera) overlay.draw(FrameController::getCurrentFps(), triangles, camera->getPosition(), settings);
            DirectXManager::present();

            FrameController::endFrame();
        }
    }

    // 終了処理
    reflections = {};
    overlay = {};
    bloom = {};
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
