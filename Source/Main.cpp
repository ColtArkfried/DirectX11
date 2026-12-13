#include "Build.h"
#include "Common.h"
#include "Utility.h"
#include "Display.h"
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

    // --city で霧の街を起動する
    const bool city = argc > 1 && String(argv[1]) == "--city";
    const bool sceneLoaded = SceneBuilder::load(city ? L"Data/Json/FogCity.json" : L"Data/Json/Layout.json");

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

            ObjectManager::updateAll();

            // シーンの描画結果をバックバッファに確定してから表示する
            const Camera* camera = ObjectManager::getMainCamera();
            const XMFLOAT3 background = camera && camera->getSettings().fogDensity > 0.0f
                ? camera->getSettings().fogColor : XMFLOAT3(0.2f, 0.2f, 0.2f);
            const float clearColor[4] = {background.x, background.y, background.z, 1.0f};
            mainTarget.begin(clearColor);
            ObjectManager::drawAll();
            mainTarget.end();
            DirectXManager::present();

            FrameController::endFrame();
        }
    }

    // 終了処理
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
