# DirectX 11 自作3Dエンジン

C++ と DirectX 11 で作っている3Dエンジンです。宇宙での飛行や射撃、霧の街での懐中電灯の見え方、キャラクターに追従するカメラの動きを、シーンを切り替えながら試せます。

現在は引数なしで起動すると **SpaceWars** が開きます。青い機体が自機、赤い機体が敵機です。画面中央の捕捉円に敵機を入れ、右クリックを押し続けると自動追尾します。F でミサイルに切り替え、緑の「LOCK ON」が出たら左クリックで発射できます。マウスカーソルを表示するには **Alt を単独で押して離します**。

## ビルドと実行

Windows で Visual Studio の C++ ツールセット v145、Windows 10 SDK、NuGet CLI、Git LFS を使います。構成は x64、C++20 です。

クローン後、Visual Studio Developer PowerShell で `DirectX11.sln` のあるディレクトリに移動して実行します。

```powershell
git lfs pull
nuget restore .\DirectX11.sln
msbuild .\DirectX11.sln /m /p:Configuration=Release /p:Platform=x64
.\x64\Release\DirectX11.exe
```

モデルや画像は Git LFS で取得します。実行時に `Data/` と `Shader/` を相対パスで参照するので、起動時もリポジトリのルートを使います。Debug ビルドでは、ビルドコマンドと実行ファイルのパスの両方を `Debug` に変更してください。

## シーンの切り替え

| 起動引数 | 開くシーン |
| --- | --- |
| 引数なし | [Layout.json](Data/Json/Layout.json) の `scene` で選択。現在は `"spacewars"` |
| `--spacewars` | [SpaceWars.json](Data/Json/SpaceWars.json) で飛行と空中戦 |
| `--city` | [FogCity.json](Data/Json/FogCity.json) の夜の街を自由視点で移動 |
| `--city --character` | 同じ街を人型キャラクターと追従カメラで移動 |
| `--character` | [Layout.json](Data/Json/Layout.json) の床や段差を配置したステージ。現在の操作対象は `kestrel` |
| `--primitives` | [Primitives.json](Data/Json/Primitives.json) で床、箱、球の形状と当たり判定を確認 |
| `--effects` | [Effects.json](Data/Json/Effects.json) で塔の生成、接触、破棄時のエフェクトを確認 |

たとえば、霧の街をキャラクターで歩く場合は次のように起動します。

```powershell
.\x64\Release\DirectX11.exe --city --character
```

Visual Studio ではプロジェクトの［プロパティ］→［デバッグ］→［コマンド引数］に指定します。`Layout.json` の起動設定を使うときは引数を空にします。

## SpaceWars の操作

| 入力 | 操作 |
| --- | --- |
| マウス移動 | 機首の向きを変更 |
| W / S / Shift | 加速 / 減速 / ブースト。離すと巡航速度に戻る |
| A / D | 左旋回 / 右旋回 |
| Space / Ctrl | 機首上げ / 機首下げ。押し続けると宙返り |
| ホイール | カメラと自機の距離を調整 |
| 右クリック長押し | 捕捉円内の敵機を追尾。離すと手動操縦に戻る |
| F | レーザーマシンガンとホーミングミサイルを切り替え |
| 左クリック / 長押し | 選択中の武器を発射。長押しで再装填後も発射 |
| Q | フレアを放出し、敵ミサイルの誘導を解除 |
| Alt 単独 | 操縦とカーソル操作を切り替え |

飛行範囲は幅 20 km、高さ 10 km、奥行き 20 km です。敵機は自機の 2.5 km 前方からスタートします。境界に近づいて `AREA LIMIT` が表示されたら、S で減速して旋回してください。

| 飛行状態 | 速度表示 | 旋回速度の上限 |
| --- | ---: | ---: |
| 減速（S） | 180 km/h | 120 度/秒 |
| 巡航 | 720 km/h | 90 度/秒 |
| 加速（W） | 1,440 km/h | 60 度/秒 |
| ブースト（Shift） | 2,880 km/h | 30 度/秒 |

ブーストの残量は画面下のゲージで確認できます。満タンで4秒間使用でき、使わない間は8秒で全回復します。使い切った場合は Shift を離し、20% 以上回復してから再加速してください。

敵機を追い越しそうなときは減速すると小回りが利きます。ブースト時は画角が広がり、カメラが少し後ろに下がります。速度や旋回性能は [SpaceWars.json](Data/Json/SpaceWars.json) の `flightSettings` で変更できます。

敵機が画面中央の円に入ると赤い枠と距離が表示されます。円の外にいるときは黄色い矢印、背後にいるときは二重矢印が目印です。

**追尾と射撃**　右クリック中も加減速と射撃は手動です。青い「TRACKING」は機首を敵機に向けている状態です。捕捉円から外れても、右ボタンを押している間は索敵範囲内の同じ敵機を追い続けます。ミサイルのロックには、敵機が捕捉円内かつ距離3.5 km以内にいて、射線が通っている必要があります。発射後は右クリックを離しても誘導が続きます。次の発射まで2秒かかります。

**ミサイルの回避**　「MISSILE / Q FLARE」の警告が出たら Q を押します。フレアは1.4秒間有効で、使用から6秒後に再使用できます。レーザーは防げません。

レーザーの最大射程は 3 km です。左右の翼から交互に発射します。片翼10発ずつ、計20発で自動再装填に入ります。隕石やデブリは機体が通り抜けられても、レーザーと敵機の視線を遮ります。現在は命中時の火花と閃光まで実装しており、機体のダメージや撃墜処理はありません。

## 地上移動と自由視点

WASD で移動し、右ドラッグで視点を回転します。キャラクター操作中は Shift で走り、Space でジャンプします。ホイールで追従距離を変えられます。`--primitives` の自由視点では、Space またはパネル外の左クリックで球を発射できます。

街では **F** で懐中電灯を切り替えます。霧の濃さは [FogCity.json](Data/Json/FogCity.json) の `fogDensity`、光の届く距離は `flashlightRange` で指定します。たとえば霧の濃さを `0.072` から `0.036` に下げると、遠くの建物の見え方を比べられます。

## 描画設定

| キー | 切り替える項目 |
| --- | --- |
| F1 | 設定パネルの開閉。SpaceWars の操縦中は計測情報とパネルの表示切り替え |
| F2 | ブルーム（明るい部分のにじみ） |
| F3 | 視錐台カリング（視野外のメッシュの描画を省く） |
| F4 | SSR（画面空間反射） |

パネルでは空の色と明るさ、霧の濃さと開始距離、遠方クリップ面を調整できます。変更は実行中だけ有効です。SpaceWars では Alt でカーソル操作に切り替えてから調整します。

## シーンを編集する

[Layout.json](Data/Json/Layout.json) の `scene` が `"spacewars"` のときは、機体や障害物を [SpaceWars.json](Data/Json/SpaceWars.json) の `objects` で編集します。`Layout.json` 自身の `objects` を使うには `"scene": "layout"` に変更し、引数なしで起動します。

[シーン JSON リファレンス](Data/Json/reference.md) に、[操作できるキューブの最小構成](Data/Json/reference.md#example)、[自機と敵機の設定](Data/Json/reference.md#flight)、[カメラと霧](Data/Json/reference.md#camera)、[FBX のマテリアル設定](Data/Json/reference.md#materials) をまとめています。

## エンジンの構成

### ObjectManager と BaseObject の派生クラス

[BaseObject](Source/Scene/BaseObject.h) は、シーンに置くオブジェクトの基底クラスです。初期化の `setup()`、毎フレームの更新を行う `update()`、後始末の `cleanup()` を純粋仮想関数として宣言し、具体的な処理は派生クラスで実装します。

```text
BaseObject
├── Character
├── Camera       視点と投影の管理
├── Light        光源の管理
├── Skybox       空の描画
└── Model        モデルの共通処理
    ├── TextureModel
    ├── NormalMapModel
    ├── PrimitiveModel
    ├── SkinnedModel
    └── ParallaxModel
```

[ObjectManager](Source/Control/ObjectManager.h) はこの継承関係の外にあり、各オブジェクトの生成から破棄までを管理します。全体を `BaseObject*` の一覧にまとめるほか、カメラやライト、モデルなどの種類ごとにも一覧を持ちます。これにより、終了時は全体をまとめて破棄でき、モデルを描画するときはモデルの一覧だけをたどれます。

[Character](Source/Scene/Character.h) は移動や武器の状態を持ち、描画は対応するモデルが担当します。どちらも ObjectManager が生成し、モデルを削除するときは Character を先に破棄します。Character だけを削除した場合はモデルが残ります。

起動時に `ObjectManager::setupAll()` でシーンに使う型を登録します。各オブジェクトの `setup()` は生成時に一度だけ呼ばれます。

例えば、[Main.cpp](Source/Main.cpp) でタワーを追加するときは、次のようにモデルの型と登録名を指定します。

```cpp
movingTower = ObjectManager::createObject<TextureModel>(L"tower");
```

1. **生成**　カメラもモデルも `ObjectManager::createObject<T>()` で生成します。`setup()` の後、`BaseObject::getType()` が返す `ObjectType` に応じて、キャラクター、カメラ、ライト、天球、モデルの各一覧に登録します。
2. **更新**　[ObjectManager.cpp](Source/Control/ObjectManager.cpp) の `updateAll()` がキャラクター、カメラ、ライト、天球、モデルの順に `update()` を呼びます。[EffectSystem](Source/Display/EffectSystem.cpp) が弾を移動させ、[CollisionSystem](Source/Utility/CollisionSystem.cpp) が移動区間での命中やモデル同士の接触を判定します。
3. **削除**　`deleteObject()` は削除フラグを立てます。描画前に `removeGarbage()` が対象を一覧から外し、`cleanup()` とデストラクターを呼びます。メモリは同じ型の生成に再利用します。
4. **描画**　[SceneRenderer](Source/Display/SceneRenderer.cpp) の `drawAll()` が影、モデル、エフェクトを描画します。半透明モデルを奥から描くための並べ替えは描画用の一覧で行い、更新順を保ちます。

生成時に受け取ったポインターは直接 `delete` せず、削除後は参照しないでください。終了時には `ObjectManager::cleanupAll()` が残ったオブジェクトと再利用用のメモリを解放します。

複数のモデルが使うメッシュとマテリアルは [ModelCache](Source/Control/ModelCache.h) が共有します。例えば同じタワーを2つ生成すると、位置や回転はそれぞれのインスタンスが持ち、同じ頂点形式のメッシュは一度だけ読み込みます。

### 当たり判定

[CollisionSystem](Source/Utility/CollisionSystem.h) に形状ごとの交差判定、弾や機体の命中判定、地形に対する移動やカメラの判定をまとめています。

CollisionSystem 内部で BVH を使って境界ボックスを階層化し、射線や移動範囲から外れた枝をまとめて除外します。障害物と地形は別々の木を持つため、障害物を動かしても地形の木は作り直しません。

### メモリプール

[MemoryPool](Source/Utility/MemoryPool.h) は同じ型のオブジェクトを複数個置ける連続領域（チャンク）を確保します。空きがあれば再利用し、使い切った時だけ次のチャンクを追加します。例えば、プリミティブを65個同時に使う場合は、1個目と65個目で確保が発生します。

#### 確保から再利用まで

```mermaid
flowchart TD
    Create["createObject&lt;T&gt;()"] --> Pool["typeid(T) で型別プールを選ぶ"]
    Pool --> Check{"空き領域がある？"}
    Check -->|ある| Take["allocate() で1個分を取り出す"]
    Check -->|ない| Add["addChunk() でまとめて確保<br/>Debug 時は DUMP で確保量を表示"]
    Add --> Take
    Take --> Build["placement new で構築"]
    Build --> Setup["setup() と管理一覧への登録"]
    Setup --> Active["使用中"]
    Active --> Flag["deleteObject() で削除を予約"]
    Flag --> Remove["removeGarbage() で一覧から外す"]
    Remove --> Destroy["destroy() で cleanup() と<br/>デストラクターを実行"]
    Destroy --> Return["release() で元のプールに返却"]
    Return -.->|同じ型を次に生成するとき| Check
    Build -.->|コンストラクターで例外| Return
    Setup -.->|初期化・登録で例外| Destroy
```

#### 終了時の一括解放

`release()` で返した領域はチャンクの一部として残ります。例えば、`PrimitiveModel` を65個生成してすべて削除すると、2チャンク分の128個の空き領域が残り、次の生成に使えます。

```mermaid
flowchart TD
    Cleanup["ObjectManager::cleanupAll()"] --> Destroy["使用中の全オブジェクトを破棄<br/>各領域を元のプールに返却"]
    Destroy --> Clear["管理一覧を空にして mPools.clear()"]
    Clear --> Pool["型ごとに MemoryPool のデストラクターを実行"]
    Pool --> Debug["Debug<br/>NEW で確保した配列を delete[] で解放"]
    Pool --> Release["Release<br/>確保時と同じアライメントで operator delete"]
```

#### 型ごとの確保数

1回の確保数は [ObjectManager.h](Source/Control/ObjectManager.h) の `chunkCount<T>()` で設定します。

| 型 | 1チャンクの個数 |
| --- | ---: |
| `Camera`、`Skybox` | 1 |
| `Light`、`SkinnedModel` | 8 |
| `PrimitiveModel` | 64 |
| その他 | 32 |

Debug ではチャンクの追加時に `DUMP` で型名、1個のサイズ、個数、容量、今回の確保量、型別合計、全体の合計をバイト単位で出力します。確保量にはアライメント調整用の余白を含みます。管理用の配列や GPU リソースは集計対象外です。削除した領域は再利用のために保持し、`cleanupAll()` で全チャンクを解放します。

### static ユーティリティの仕組みと利点

`static` メンバー関数は、インスタンスを作らずにクラス名から呼び出せます。例えば、モデルが参照する画像の検索には [TexturePathResolver](Source/Utility/TexturePathResolver.h) を使います。

```cpp
const auto texturePath = Ark::Utility::TexturePathResolver::resolve(modelFile, searchRoot, rawUtf8);
```

画像名からファイルを探すときは、検索先ごとに画像の索引を作り、`inline static` メンバーの `mIndexCache` に保存します。複数のモデルが同じフォルダーを検索しても索引を共有できるため、モデルごとにフォルダーを走査する手間を省けます。

索引はモデルを破棄した後も残ります。実行中に画像を追加した場合は `TexturePathResolver::clearCache()` で索引を破棄すると、次に索引が必要になったときに作り直されます。

### 名前空間で機能をまとめる利点

`Ark` の下に機能ごとの名前空間を設け、フォルダー名と集約ヘッダー名を揃えています。

| 名前空間 | 集約ヘッダー | 主な役割 |
| --- | --- | --- |
| `Ark::Display` | [Display.h](Source/Display.h) | ウィンドウ、フレーム時間、シーン描画、照明、影、エフェクトの管理 |
| `Ark::Device` | [Device.h](Source/Device.h) | 入力の取得や Direct3D 11 の制御 |
| `Ark::Scene` | [Scene.h](Source/Scene.h) | キャラクター、カメラ、ライト、天球、モデルなどの登録対象 |
| `Ark::Control` | [Control.h](Source/Control.h) | シーンの読み込み、オブジェクト管理、操作、リソース管理 |
| `Ark::Utility` | [Utility.h](Source/Utility.h) | 回転の計算やファイル検索などの共通処理 |

例えば、`Ark::Control::ObjectManager` という名前から、実装は `Source/Control/` にあり、利用するには `Control.h` を読み込めばよいと分かります。別のライブラリに同名のクラスがあっても、名前空間まで指定すれば区別できます。

各集約ヘッダーには、対応するフォルダー直下のヘッダーだけをまとめます。複数の機能を使う `.cpp` でも、先頭の `#include` を見れば、どのモジュールを使っているかを把握できます。
