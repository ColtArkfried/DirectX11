#include "../Scene.h"
#include "../Control.h"

std::vector<BaseObject*>                                        ObjectManager::mAllObjects;
std::vector<Character*>                                        ObjectManager::mCharacters;
std::vector<Camera*>                                            ObjectManager::mCameras;
std::vector<Light*>                                             ObjectManager::mLights;
std::vector<Skybox*>                                            ObjectManager::mSkyboxes;
std::vector<Model*>                                             ObjectManager::mModels;
std::unordered_map<std::type_index, Utility::MemoryPool>        ObjectManager::mPools;

// -------------------------------------------------------------------
// シーンで使用する型の登録
// -------------------------------------------------------------------
void ObjectManager::setupAll(void)
{
    SceneBuilder::registerType<Camera>(L"Camera");
    SceneBuilder::registerLight(L"DirectionalLight", LightType::eDirectional);
    SceneBuilder::registerLight(L"PointLight", LightType::ePoint);
    SceneBuilder::registerType<Skybox>(L"Skybox");
    SceneBuilder::registerModel<NormalMapModel>(L"NormalMapModel");
    SceneBuilder::registerModel<TextureModel>(L"TextureModel");

    SceneBuilder::registerCharacter();
    SceneBuilder::registerModel<PrimitiveModel>(L"PrimitiveModel");
}

// -------------------------------------------------------------------
// オブジェクトの識別タイプに応じて登録
// -------------------------------------------------------------------
void ObjectManager::registerObject(BaseObject* obj)
{
    mAllObjects.push_back(obj);

    try
    {
        switch(obj->getType())
        {
        case ObjectType::eCharacter:
            mCharacters.push_back(static_cast<Character*>(obj));
            break;

        case ObjectType::eCamera:
            mCameras.push_back(static_cast<Camera*>(obj));
            break;

        case ObjectType::eLight:
            mLights.push_back(static_cast<Light*>(obj));
            break;

        case ObjectType::eSkybox:
            mSkyboxes.push_back(static_cast<Skybox*>(obj));
            break;

        case ObjectType::eModel:
            mModels.push_back(static_cast<Model*>(obj));
            break;

        case ObjectType::eNullObject:
            break;
        }
    }
    catch(...)
    {
        // 種類別の登録に失敗したら全体の一覧にも残さない
        mAllObjects.pop_back();
        throw;
    }
}

// -------------------------------------------------------------------
// キャラクター、カメラ、ライト、天球、モデルの順に更新
// -------------------------------------------------------------------
void ObjectManager::updateAll(void)
{
    // 更新中の追加で配列が再確保されても次の要素を参照できるようにする
    const auto updateObjects = [](const auto& objects)
    {
        for(size_t i = 0; i < objects.size(); ++i)
        {
            BaseObject* obj = objects[i];
            if(obj->getProcessFlag() && !obj->getDeleteFlag())
            {
                obj->update();
            }
        }
    };

    updateObjects(mCharacters);
    updateObjects(mCameras);
    updateObjects(mLights);
    updateObjects(mSkyboxes);
    updateObjects(mModels);
}

// -------------------------------------------------------------------
// オブジェクトを破棄して領域を元のプールに戻す
// -------------------------------------------------------------------
void ObjectManager::destroy(BaseObject* obj) noexcept
{
    auto& pool      = mPools.at(typeid(*obj));
    void* rawMemory = dynamic_cast<void*>(obj);

    try
    {
        obj->cleanup();
    }
    catch(...)
    {
        OutputDebugStringW(L"オブジェクトの終了処理に失敗しました。");
    }

    obj->~BaseObject();
    pool.release(rawMemory);
}

// -------------------------------------------------------------------
// 削除フラグの付いたオブジェクトの破棄
// -------------------------------------------------------------------
void ObjectManager::removeGarbage(void)
{
    // モデルへの参照が有効なうちにキャラクターを破棄する
    for(auto* character : mCharacters)
    {
        if(character->getModel().getDeleteFlag()) character->deleteObject();
    }

    const size_t count = mCharacters.size();
    swapAndPopGarbage(mCharacters);
    bool removed = count != mCharacters.size();
    if(removed)
    {
        std::erase_if(mAllObjects, [](BaseObject* obj)
        {
            if(obj->getType() != ObjectType::eCharacter || !obj->getDeleteFlag()) return false;
            destroy(obj);
            return true;
        });
    }

    // 各カテゴリ配列から除外(この時点ではポインタの整理のみ)
    swapAndPopGarbage(mCameras);
    swapAndPopGarbage(mLights);
    swapAndPopGarbage(mSkyboxes);
    swapAndPopGarbage(mModels);

    // マスター配列からの Swap and Pop と、プールへのメモリ返却

    for(size_t i = 0; i < mAllObjects.size(); )
    {
        BaseObject* obj = mAllObjects[i];
        if(obj->getDeleteFlag())
        {
            destroy(obj);

            mAllObjects[i] = mAllObjects.back();
            mAllObjects.pop_back();
            removed = true;
        }
        else
        {
            ++i;
        }
    }

    // オブジェクトが手放したリソースを解放する
    // ※同じモデルを頻繁に作り直す場合は、ここから外してシーン切り替え時だけ呼ぶ運用にする
    if(removed)
    {
        ModelCache::releaseUnusedResources();
    }
}

// -------------------------------------------------------------------
// 読み込み前のオブジェクトを残し、追加分だけを逆順に破棄
// -------------------------------------------------------------------
void ObjectManager::rollback(size_t first)
{
    while(mAllObjects.size() > first)
    {
        BaseObject* obj = mAllObjects.back();
        mAllObjects.pop_back();

        // 登録の逆順なので各一覧の末尾だけを確認する
        const auto removeLast = [obj](auto& objects)
        {
            if(!objects.empty() && objects.back() == obj) objects.pop_back();
        };

        removeLast(mCharacters);
        removeLast(mCameras);
        removeLast(mLights);
        removeLast(mSkyboxes);
        removeLast(mModels);
        destroy(obj);
    }

    ModelCache::releaseUnusedResources();
}

// -------------------------------------------------------------------
// 全オブジェクトの終了処理
// -------------------------------------------------------------------
void ObjectManager::cleanupAll(void)
{
    // Swap and Pop で生成順が変わってもモデルより先に参照を外す
    for(auto*& obj : mAllObjects)
    {
        if(obj->getType() != ObjectType::eCharacter) continue;
        destroy(obj);
        obj = nullptr;
    }
    mCharacters.clear();

    for(auto* obj : mAllObjects)
    {
        if(obj) destroy(obj);
    }

    mAllObjects.clear();
    mCameras.clear();
    mLights.clear();
    mSkyboxes.clear();
    mModels.clear();

    // 全オブジェクトの破棄後にチャンクを一括解放
    mPools.clear();
}
