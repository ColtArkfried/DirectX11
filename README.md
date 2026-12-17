# DirectX 11 自作3Dエンジン

C++ と DirectX 11 で作っている3Dエンジンです。宇宙での飛行や射撃、霧の街での懐中電灯の見え方、キャラクターに追従するカメラの動きを、シーンを切り替えながら試せます。

現在は引数なしで起動すると **SpaceWars** が開きます。青い機体が自機、赤い機体が敵機です。マウスで敵機に照準を合わせ、左クリックでレーザーを発射します。マウスカーソルを表示するには **Alt を単独で押して離します**。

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
| `--spacewars` | [SpaceWars.json](Data/Json/SpaceWars.json) で飛行とレーザー射撃 |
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
| 左クリック / 長押し | レーザーを単発 / 連続発射 |
| Alt 単独 | 操縦とカーソル操作を切り替え |

敵機が画面中央の円に入ると赤い枠と距離が表示されます。円の外にいるときは黄色い矢印、背後にいるときは二重矢印が目印です。

レーザーは左右の翼から交互に発射します。片翼10発ずつ、計20発で自動再装填に入ります。隕石やデブリは機体が通り抜けられても、レーザーと敵機の視線を遮ります。現在は命中時の火花と閃光まで実装しており、機体のダメージや撃墜処理はありません。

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
