# シーン JSON リファレンス

[README のビルド手順](../../README.md) に従い、リポジトリのルートから起動する。JSON は起動時に読み込まれるため、変更後はアプリを再起動する。

**現在の起動設定は `"scene": "spacewars"`。** 引数なしで起動すると [Layout.json](Layout.json) が起動シーンを選び、[SpaceWars.json](SpaceWars.json) がカメラ、機体、障害物を配置する。`Layout.json` の中にある床や `kestrel` を表示したいときは、`scene` を `"layout"` に変更する。

[動作例](#example) ・ [起動設定](#startup) ・ [型一覧](#types) ・ [モデル共通](#model) ・ [キャラクター](#character) ・ [飛行と敵機](#flight) ・ [基本形状](#primitive) ・ [FBX とシェーダー](#assets) ・ [カメラ](#camera) ・ [描画設定](#panel) ・ [空](#sky) ・ [光源](#lights) ・ [エフェクト](#effects) ・ [マテリアル](#materials) ・ [エラー対処](#errors)

<a id="example"></a>
## 1. 操作できるキューブの最小構成

次のブロックは `Layout.json` 全体の例。以降の `type` を含む例は、選択したシーンの `objects` 配列に入れる要素を示す。既存のプレイヤーを差し替えるときは、元の `"player": true`、`"control": "user"` または `"control": "both"` の要素を置き換える。

```json
{
    "scene": "layout",
    "objects": [
        { "type": "Camera" },
        { "type": "DirectionalLight", "direction": [0.5, -1, 0.45] },
        {
            "type": "Character",
            "player": true,
            "model": "cube",
            "position": [0, 0, -2],
            "rotation": [0, 0, 0],
            "scale": 1.0,
            "baseColor": 0.9,
            "roughness": 0.40
        },
        {
            "type": "PrimitiveModel",
            "model": "floor",
            "position": [0, 0, 0],
            "scale": [100, 0, 100],
            "baseColor": [0.09, 0.11, 0.14]
        }
    ]
}
```

起動するとカメラがキューブの背後に付き、W で +Z 方向へ進む。`position` は足元なので、一辺 1 のキューブの中心は Y = 0.5 になる。床を取り除くと重力で落下する。

<a id="startup"></a>
## 2. 起動設定とファイルの選択

### 起動設定と配置ファイルのルート

`scene`、`character`、`characterShader` は引数なしで起動したときに `Layout.json` から読み込む。`objects` と `laserHalfExtents` は、選択された配置ファイルのルートから読み込む。

| キー | 型 | 省略時 | 意味 |
| --- | --- | --- | --- |
| `scene` | 文字列 | `"layout"` | 下表のシーンを選ぶ。ファイル名の直接指定は不可 |
| `objects` | オブジェクト配列 | 配置を読むファイルで必須 | カメラ、光源、モデルなどを配列順に生成する |
| `laserHalfExtents` | 正の有限数3個 | 境界なし | 原点から各軸のレーザー消滅境界までの距離。[飛行とレーザー](#flight)を参照 |
| `character` | 真偽値 | `false` | `layout` と `city` で、明示したプレイヤーがいない場合の操作対象を決める |
| `characterShader` | 文字列 | `"Skinned.hlsl"` | `character` によって自動生成する人型に適用。配置済みのキャラクターには各要素の `shader` を使う |

| `scene` | `objects` を編集するファイル | 起動時の動作 |
| --- | --- | --- |
| `"spacewars"` | [SpaceWars.json](SpaceWars.json) | 青い直方体を操縦し、隕石・デブリの間を飛行する |
| `"layout"` | [Layout.json](Layout.json) | 自分で配置したシーン。床や階段を使う場合の基本構成 |
| `"city"` | [FogCity.json](FogCity.json) | NYC と霧。街のメッシュを使って地面や壁を判定する |
| `"primitives"` | [Primitives.json](Primitives.json) | 床、箱、球などの形状を確認する |
| `"effects"` | [Effects.json](Effects.json) | 配置したオブジェクトに加え、移動する塔をアプリが周期的に生成・削除する |

**別のシーンを選ぶと、Layout.json の objects は使われない。** 配置の合成や継承は行わない。たとえば街を歩くには、既存の `Layout.json` のルートで次の2項目を設定する。`objects` は残しておけば `"layout"` に戻したときに再利用できる。

```json
{
    "scene": "city",
    "character": true
}
```

この例では [FogCity.json](FogCity.json) のカメラ位置を基準に路面を探し、人型を自動生成する。街でキューブを操作したい場合は `FogCity.json` の `objects` に `"player": true` のキューブを配置する。初期位置は路面上で壁と重ならない場所を選ぶ。

### 起動引数と優先順位

引数を1つでも渡すと、ルートの `scene`、`character`、`characterShader` の代わりに起動引数で選択する。選択されたファイルの `objects` 内の `control`、`player`、`shader` は引き続き有効。

| 引数 | 対応する設定 |
| --- | --- |
| `--spacewars` | `spacewars` |
| `--city` | `city` |
| `--effects` | `effects` |
| `--primitives` | `primitives` |
| `--character` | `layout` または `city` で `character` を有効にする |

シーン指定が複数あると `--city`、`--effects`、`--primitives`、`--spacewars` の順で優先する。引数があって上記のシーン指定がなければ `layout`。`--character` 単独でも `layout` が開く。専用の `--layout` は実装されていない。例として `.\x64\Debug\DirectX11.exe --city --character` で街を歩ける。

<a id="types"></a>
## 3. objects と型一覧

- ファイルは UTF-8（BOM なし）、CRLF、末尾改行で保存する。シーンの読み込みは `//` と `/* … */` のコメントに対応する。末尾の余分なカンマは不可。
- 各要素には文字列の `type` が必須。キーと型名は大文字・小文字を区別する。真偽値は `true` / `false` と書く。数値や真偽値を引用符で囲まない。
- この文書の「3数値」は数値をちょうど3つ持つ配列。座標は `[X, Y, Z]` で Y が上、色は `[R, G, B]`。距離はワールド単位、回転は度数で指定する。
- `objects` の未知のキーはエラーになる。共通パーサーが受け取っても対象の型に適用できない項目は警告または無視になる。ルートの未知のキーは検出されないため、特に `scene` の綴りに注意する。

| `type` | 用途 | `model` の扱い |
| --- | --- | --- |
| [Camera](#camera) | 視点、霧、懐中電灯 | 指定不可 |
| [Skybox](#sky) | 背景と環境マップ | 指定不可。`texture` で画像を指定 |
| [DirectionalLight](#lights) | 平行光源 | 指定不可 |
| [PointLight](#lights) | 点光源 | 指定不可 |
| [Character](#character) | 制御方式を選べるキャラクター | 人型、基本形状、FBX。省略時は `character` |
| [SkinnedModel](#character) | 人型用の互換名 | `character` のみ。省略可 |
| [PrimitiveModel](#primitive) | 基本形状 | `floor`、`cube`、`sphere` のいずれかが必須 |
| [TextureModel](#assets) | テクスチャ付き FBX | アセットキーが必須 |
| [NormalMapModel](#assets) | 接線を使う法線マップ付き FBX | アセットキーが必須 |

<a id="model"></a>
## 4. モデル共通のキー

`Character`、`SkinnedModel`、`PrimitiveModel`、`TextureModel`、`NormalMapModel` に適用する。

| キー | 型・範囲 | 省略時 | 意味 |
| --- | --- | --- | --- |
| `model` | 文字列 | 型一覧を参照 | 使用する形状またはアセット |
| `shader` | 文字列 | 型ごとの既定 HLSL | この要素の描画に使うファイル |
| `position` | 3数値 | `[0, 0, 0]` | ワールド座標。キャラクターは足元、通常のモデルはモデル原点 |
| `rotation` | 3数値 | `[0, 0, 0]` | 各軸の回転角。操作中の向きには Y 軸を使う |
| `scale` | 数値または3数値 | `1`。人型は `0.01` | `2` は `[2, 2, 2]` と同じ。軸別に幅・高さ・奥行きを変えられる |
| `baseColor` | 0～1 の数値または同範囲の RGB | 白、単色指定なし | 数値はグレー。`0.9` は `[0.9, 0.9, 0.9]` と同じ。透明度の4要素目は不可 |
| `roughness` | 数値 0～1 | `0.65`。Character と SkinnedModel は `0.36` | 表面の粗さ。小さいほど反射が鋭くなる |
| `metallic` | 数値 0～1 | `0` | 金属度。0 は非金属、1 は金属 |
| `cameraIgnore` | 真偽値 | `false` | 遮蔽物の判定対象から外す。プレイヤーの移動衝突は残る |
| `effects` | オブジェクト | 全項目無効 | [生成・接触・破棄時のエフェクト](#effects) |

`baseColor` を省略すると、基本形状の既定シェーダーは格子などの模様を描く。箱や球に白を明示する場合は `"baseColor": 1` と書く。床の格子や軸の表示は色を指定しても残る。材質の反映方法はシェーダーによって異なる。

<a id="character"></a>
## 5. Character と SkinnedModel

描画は `model`・`modelType`・`shader`、誰が動かすかは `control` で指定する。同じモデルを複数回配置しても、移動方向、ジャンプ、着地、モーションは個体ごとに管理される。

### 操作の指定

| `control` | ユーザー入力 | プログラム指示 | 指示がないとき |
| --- | --- | --- | --- |
| `"none"` | 無効 | 無効 | 配置位置を維持。人型は待機モーションを再生 |
| `"user"` | 有効 | 無効 | WASD、Shift、Space で操作 |
| `"program"` | 無効 | 有効 | 地上では水平移動を止め、重力と着地の処理を続ける。敵機は自律飛行する |
| `"both"` | 有効 | 有効 | 指示のある更新だけ移動・走行・ジャンプを上書きし、次の更新で入力に戻る |

- `id` はシーン内で一意の空でない文字列。`program` と `both` には必須。配列の順番が変わっても同じ名前で指示できる。
- `user` と `both` は合わせて1体まで。メインの `Camera` がその個体を追従する。`both` に指示中も右ドラッグとホイールは使える。`program` は複数体に指定でき、自由カメラ中も動く。
- 地上で操作する個体には着地できる床または街の路面を用意する。キャラクター同士の押し合いは行わない。固定の壁や足場には `PrimitiveModel` を使う。

### 見た目の指定

| `model` | `modelType` | 既定の `shader` | 既定の `scale` | +Z を向く Y 軸回転 |
| --- | --- | --- | --- | --- |
| `character` | `SkinnedModel` | `Skinned.hlsl` | `0.01` | 180 度 |
| `cube`、`sphere` | `PrimitiveModel` | `Primitive.hlsl` | `1` | 0 度 |
| FBX キー | `TextureModel` | `Texture.hlsl` | `1` | 0 度を移動の基準とする |
| FBX キー | `NormalMapModel` | `NormalMap.hlsl` | `1` | 0 度を移動の基準とする |

`modelType` を省略すると上から最初に一致する行を使う。法線マップ付き FBX は `"modelType": "NormalMapModel"` と明示する。モデルに対応した HLSL を `shader` で個別に指定できる。

ボーンアニメーションは同梱の `Data/Assets/character/` 専用。`"type": "SkinnedModel"` は人型の互換名。基本形状と静的 FBX は読み込み時のメッシュ境界とスケールから足元と注視点の高さを決め、モデル全体を移動・回転させる。

### モデルの前方を合わせる

`modelYaw` は Character の見た目を Y 軸まわりに補正する角度（度数、既定値 0）。`rotation` で決まる初期の進行方向と追従カメラの向きは維持される。移動中の旋回にも同じ補正を適用する。左向き（−X）のモデルを前方（+Z）に合わせるには 90 を指定する。同梱の `fighter_ship` は FBX 側で向きを調整済みのため、補正は不要。

```json
{
    "type": "Character",
    "control": "user",
    "model": "fighter_ship",
    "flight": true,
    "rotation": [0, 0, 0],
    "position": [0, 0, -2],
    "scale": 0.001
}
```

<a id="flight"></a>
### 飛行とレーザー

SpaceWars の自機と敵機はどちらも `Character`。機体の動きは `flight`、操作方法は `control`、自律的に追跡・射撃するかどうかは `enemy` で決まる。

| キー | 省略時 | 指定方法 |
| --- | --- | --- |
| `flight` | `false` | `true` で飛行する。重力と地上の移動衝突を適用しない |
| `enemy` | `false` | `true` で敵機として動く。`flight: true`、`control: "program"`、一意の `id` が必須 |
| `modelYaw` | `0` | 見た目の前方を補正する角度（度）。地上でも使用可 |

次は [SpaceWars.json](SpaceWars.json) の `objects` にある自機と敵機を抜き出した例。差し替える場合はこの2要素を置き換え、カメラや光源は残す。`nightjar` は敵機の識別子で、描画する形状は `model` の `cube` で決まる。

```json
[
    {
        "type": "Character",
        "control": "user",
        "flight": true,
        "model": "cube",
        "position": [0, 0, 0],
        "scale": [0.65, 0.24, 1.8],
        "baseColor": [0.06, 0.55, 1.0],
        "roughness": 0.45
    },
    {
        "type": "Character",
        "id": "nightjar",
        "control": "program",
        "flight": true,
        "enemy": true,
        "model": "cube",
        "position": [0, 0, 23],
        "rotation": [0, 180, 0],
        "scale": [0.65, 0.24, 1.8],
        "baseColor": [1.0, 0.08, 0.04],
        "roughness": 0.45
    }
]
```

#### 操縦と射撃

ユーザー操作時は加減速のキーを離すと毎秒 4.8 の巡航速度に戻る。機体は障害物の `cube` を通り抜けられる。

| 飛行中の操作 | 動作 |
|---|---|
| W / S | 毎秒 14 まで加速 / 押している間は停止まで減速 |
| Shift | 毎秒 24 まで加速 |
| A / D | 機体を傾けて左旋回 / 右旋回。約 46 度/秒まで徐々に加速し、離すと緩やかに止まる |
| Space / Ctrl | 機首上げ / 機首下げ。押し続けると背面飛行を経て宙返りする |
| Alt 単独 | SpaceWars で操縦とカーソル操作を切り替える。起動時は操縦モード |
| マウス移動 / ホイール | SpaceWars の操縦中は機首の向き / 追従距離を調整。他のシーンの飛行では右ドラッグで操舵 |
| 左クリック | 左右の翼から交互に青いレーザーを発射。長押しで連射。カーソル表示中も設定パネルの外で発射できる。パネルからのドラッグ中は発射しない |

- **発射と再装填**　左右の翼から交互に 0.17 秒間隔で発射する。左翼から始まり、各翼 10 発、計 20 発を使い切ると 2.5 秒で自動再装填する。長押し中は再装填後に連射を再開する。
- **目標表示**　画面上部に方位角、中央に照準を表示する。捕捉円の半径は画面短辺の 18%。円内の敵機には赤い枠とカメラからの距離、円外には黄色い矢印、背後には二重矢印を表示する。
- **残弾表示**　画面下の左右に各翼の武器名と残弾を表示する。ゲージの 1 目盛りが 1 発に対応する。再装填中は残り時間を表示する。

#### レーザーの射程と当たり判定

レーザーの速さは毎秒 72。シーンファイルのルートで `"laserHalfExtents": [100, 60, 100]` を指定すると、原点を中心に X・Z は ±100、Y は ±60 で両陣営のレーザーが消える。各軸には正の数を指定する。範囲外の発射位置からは生成せず、境界では火花を出さない。機体の移動範囲は制限しない。省略すると境界はなく、どちらの場合も最長寿命は 1.8 秒。

レーザーは相手側の飛行機体（ユーザー操作機または敵機）と `PrimitiveModel` の cube のうち、最初に触れた対象で消える。機体の判定には姿勢に合わせて回転する境界ボックスを使う。自機、味方、その他の Character は対象外。命中位置に火花と閃光を表示する。HP の減少や破壊は行わない。

#### 敵機の設定

`"enemy": true` で自律飛行を有効にする（既定は `false`）。`"control": "program"`、一意の `id`、`"flight": true` が必要。[SpaceWars.json](SpaceWars.json) では ID が `nightjar` の赤い直方体が該当する。

| 状態 | 動作と遷移条件 |
|---|---|
| 索敵 | 旋回しながら全方向を調べる。距離 65 以内で機体間に cube がなければ追跡へ移る |
| 追跡 | 最大約 37 度/秒で水平旋回し、毎秒 9 を上限に距離 15 まで接近する。プレイヤーを前方に 2.5 秒間捉え続けると攻撃へ移る |
| 攻撃 | 追跡を続け、機首とプレイヤーの方向のずれが水平・上下ともに 0.12 ラジアン（約 6.9 度）未満の間、左右の翼から交互に赤いレーザーを連射する |

プレイヤーが敵機の後方に回ると追跡時間をリセットし、再び前方に捉えるまで攻撃しない。追跡中または攻撃中に距離が 65 を超えるか cube に遮られると、索敵に戻り追跡時間をリセットする。

#### プログラムからの飛行指示

プログラムから飛行させるときは `CharacterCommand` の `x`、`y`、`z` でワールド座標の移動方向を指定する。`throttle` は速度倍率（0～3、既定 1）、`bank` は機体の傾き（ラジアン）。基本速度は毎秒 8、`run` 有効時は毎秒 24。`jump` は無視する。

### 複数体の例

次の配列は `objects` に追加するキャラクター3体分。各要素をカメラや床と同じ階層に置く。既存のユーザー操作対象は置き換える。

```json
[
    {
        "type": "Character",
        "id": "hero",
        "control": "both",
        "model": "cube",
        "position": [0, 0, -2],
        "baseColor": 0.9
    },
    {
        "type": "Character",
        "id": "guide",
        "control": "program",
        "model": "character",
        "shader": "Skinned.hlsl",
        "position": [-2, 0, 0],
        "rotation": [0, 180, 0]
    },
    {
        "type": "Character",
        "control": "none",
        "modelType": "TextureModel",
        "model": "tower",
        "shader": "Texture.hlsl",
        "scale": 0.024,
        "position": [4, 0, 3]
    }
]
```

### C++ から指示する

[Main.cpp](../../Source/Main.cpp) のメインループで `controller.update(...)` の前に `submit` を呼ぶ。直前の例の `guide` を +X 方向に歩かせるには、毎フレーム指示を送る。`hero` への指示はジャンプを始めるフレームだけ送る。

```cpp
controller.submit(L"guide", {.x = 1.0f});

// 右前方へ走りながらジャンプさせるフレームだけ送る
controller.submit(L"hero", {.x = 1.0f, .z = 1.0f, .run = true, .jump = true});
```

地上移動では [CharacterCommand](../../Source/Scene/Character.h) の `x` と `z` はワールド座標の移動方向。有限の数値を使い、両方 0 なら停止する。方向の長さで速度は変わらない。`run` で走行を選び、`jump` は接地中にジャンプを開始する。省略値は各軸が 0、各フラグが `false`。

指示は次の更新で1回だけ消費する。連続移動は毎フレーム送り、ジャンプは開始時に1回だけ送る。同じ個体への指示が複数あれば最後の有効な指示を使う。`both` に `{}` を送るとその更新ではキー入力による移動も止まる。`submit` は受理時に `true`、対象がない場合や制御方式・数値が不正な場合などに `false` を返す。

### 既存の player とルート設定

`player` と `control` は同じ要素に併記できない。`"player": true` は `"control": "user"` と同じ。`player` が false または省略で `control` も省略した個体は、従来の自動選択の候補になる。

`layout` または `city` でルートの `character` が `true` のとき、ユーザー操作の指定がなければ先頭の候補を操作する。候補がなければ人型を生成する。`layout` の自動生成位置は `[0, 0, -2]`。明示した `none` や `program` は自動選択されない。自由視点を使う場合は `user`、`both`、`"player": true` を置かず、ルートの `character` を省略または `false` にする。

### 地上移動と自由カメラの操作

| 入力 | プレイヤー操作時 | 自由カメラ時 |
| --- | --- | --- |
| W / A / S / D | カメラの水平向きを基準に前・左・後・右へ移動 | 視点を移動 |
| Shift ＋ 移動 | 走る | 走行切り替えなし |
| Space | 接地中にジャンプ | `layout` と `primitives` では球を発射 |
| 左クリック | 操作用の球は発射しない | 同じ2シーンでパネル外をクリックすると球を発射 |
| 右ドラッグ | キャラクターの周りを旋回 | 視線の向きを変更 |
| ホイール | 追従距離を変更。初期値 3.3、設定範囲 2.3～8 | 追従距離の変更なし |
| F | 懐中電灯の切り替え | 同左 |

通常移動は毎秒 1.65、走行は毎秒 4.6。移動速度、ジャンプ力、追従距離の初期値は現在の JSON には設定項目がない。`Camera.walkSpeed` は自由カメラにだけ効く。障害物の回避中はカメラが設定距離より近くなることがある。

<a id="primitive"></a>
## 6. PrimitiveModel

FBX を使わずに形状を生成する。既定のシェーダーは `Primitive.hlsl`。`player` は指定できない。操作できる箱は `"type": "Character"` と `"model": "cube"` を組み合わせる。

| `model` | `scale: 1` の形状と原点 | プレイヤーとの関係 |
| --- | --- | --- |
| `"floor"` | XZ 平面上の一辺 1 の床。原点は中央 | 上面に着地できる。広さは `[幅, 0, 奥行き]` で指定 |
| `"cube"` | 一辺 1 の立方体。原点は中心 | 上面に着地でき、側面で移動を止める |
| `"sphere"` | 直径 1 の球。原点は中心 | 歩行用の床や壁には使われない |

次の箱は底面が Y = 0、上面が Y = 0.2 になる。歩行時に乗り越えられる段差の上限は 0.27。床と箱の歩行判定は位置とスケールを使い、回転角は反映しない。

```json
{
    "type": "PrimitiveModel",
    "model": "cube",
    "position": [0, 0.1, 2.3],
    "scale": [3, 0.2, 0.6],
    "baseColor": [0.54, 0.61, 0.69]
}
```

<a id="assets"></a>
## 7. FBX とシェーダー

### TextureModel と NormalMapModel

`model` には拡張子を付けずにアセットキーを書く。単独のキー `tower` は `Data/Assets/tower/model/tower.fbx` を指す。`nyc`、`ground`、`bricks`、`hotel` も同じ命名規則。FBX の大きさに応じて `scale` を調整する。

```json
{
    "type": "TextureModel",
    "model": "tower",
    "shader": "Texture.hlsl",
    "position": [0, 0, 6],
    "scale": 0.024
}
```

```json
{
    "type": "NormalMapModel",
    "model": "bricks",
    "shader": "NormalMap.hlsl",
    "position": [2, 0, 3]
}
```

**パスに含まれるスラッシュに注意。** 現在の `importModel` は最初の `/` より前をアセット名とし、`model/` の後ろにはキー全体を付ける。たとえば `ground/broken` は `Data/Assets/ground/model/ground/broken.fbx` に解決される。ファイルの実際の配置と照合する。

### shader の指定規則

| 対象 | 省略時 | 頂点データの特徴 |
| --- | --- | --- |
| `TextureModel` | `Texture.hlsl` | 位置、法線、UV |
| `NormalMapModel` | `NormalMap.hlsl` | 位置、法線、UV、接線 |
| `PrimitiveModel`、箱・球の `Character` | `Primitive.hlsl` | TextureModel と同じ頂点形式 |
| 人型の `Character`、`SkinnedModel` | `Skinned.hlsl` | 接線、ボーン番号、ウェイトを含む |

- `"Texture.hlsl"` と `"Shader/Texture.hlsl"` は同じファイルを指す。`Shader/` 配下のサブディレクトリも指定できる。絶対パス、`..`、`.hlsl` 以外の拡張子は不可。
- 起動時に `VS_Main` と `PS_Main` がコンパイルされる。新しい HLSL は型の頂点入力、定数バッファ、テクスチャの割り当てに合わせる。`shader` だけを変更してもモデルの読み込み方式は変わらない。
- `Skybox`、ブルーム、画面空間反射などのシェーダーは対象外。FBX のテクスチャはマテリアルから読む。`objects` の `texture` で画像を指定できるのはスカイボックス。

<a id="camera"></a>
## 8. Camera

`objects` の先頭の `Camera` がメインカメラになる。通常は1台配置する。プレイヤー操作中はコントローラーが位置と注視点を毎フレーム更新する。起動時の `position` と `lookAt` の検証は追従時にも行われる。

| キー | 型・範囲 | 省略時 | 意味 |
| --- | --- | --- | --- |
| `position` | 3数値 | `[0, 2, -10]` | 初期の視点 |
| `lookAt` | 3数値 | `[0, 1, 0]` | 初期の注視点。方向ベクトルではなくワールド座標 |
| `walkSpeed` | 0 以上 | `0` | 正の値は毎秒の水平移動距離。0 は視線の上下成分も使う自由移動 |
| `fogColor` | RGB、各 0～1 | `[0.2, 0.2, 0.2]` | 霧の色。3要素が必要 |
| `fogStart` | 0 以上 | `0` | 霧がかかり始める距離 |
| `shadows` | 真偽値 | `true` | `false` で平行光源と懐中電灯のシャドウマップ生成を停止する |
| `fogDensity` | 0 以上 | `0` | 霧の密度。0 で無効 |
| `flashlightRange` | 0 以上 | `0` | 懐中電灯の到達距離。正の値なら初期点灯、F で切り替え |
| `flashlightIntensity` | 0 以上 | `3` | 懐中電灯の強さ |

数値は有限値を使う。視点と注視点は XZ 平面上で 0.0001 以上離す。真上・真下だけを向く設定はエラーになる。`walkSpeed: 0` は移動停止を意味しない。歩く速さを安定させたいときは正の値を指定する。

```json
{
    "type": "Camera",
    "position": [4, 1.62, -85],
    "lookAt": [4, 1, -79],
    "walkSpeed": 2.7,
    "fogColor": [0.245, 0.28, 0.315],
    "fogStart": 4.5,
    "fogDensity": 0.072,
    "flashlightRange": 18,
    "flashlightIntensity": 4
}
```

<a id="panel"></a>
### 実行中の描画設定

F1 でパネルを開閉する。SpaceWars の操縦中は F1 で計測情報とパネルの表示を切り替え、Alt 単独でカーソル操作に移る。F2 はブルーム、F3 は視錐台カリング、F4 は画面空間反射（SSR）の切り替え。ブルームと SSR はそれぞれ初期化に成功した場合に使える。

| パネルの項目 | 調整範囲 | JSON での指定 |
| --- | --- | --- |
| Sky red / green / blue | 各 0～1 | 実行中のみ。空と背景色に掛ける RGB |
| Brightness | 0～4 | 実行中のみ。空と背景色の明るさ |
| Fog density | 0～0.2 | `Camera.fogDensity` |
| Fog start | 0～50 | `Camera.fogStart` |
| Far clip | 5～1000 | 実行中のみ。遠方クリップ面の距離 |

スライダーの範囲はパネルでの調整幅。JSON で指定する霧の値には上表のスライダー上限は適用されない。パネルの変更はファイルに保存されない。霧の設定を残すには、選択中のシーンの `Camera` に書き戻す。`skyTint`、`skyBrightness`、`farZ` を JSON に追加すると未知のキーとしてエラーになる。

<a id="sky"></a>
## 9. Skybox

`Camera.fogDensity` が正のときは背景を霧の色で塗り、スカイボックスの描画を省く。環境光には引き続きキューブマップを使う。空の画像を確認するには `fogDensity` を 0 にする。

`texture` に [Data/Assets/skybox/texture/](../Assets/skybox/texture/) 内のキューブマップ画像のファイル名を拡張子付きで指定する。空文字列や読み込めないファイルはエラー。省略すると画像が設定されず、空は描画されない。空を使わないシーンでは要素ごと省略できる。

```json
{
    "type": "Skybox",
    "texture": "Cubemap_Sky_15-512x512.png"
}
```

<a id="lights"></a>
## 10. DirectionalLight と PointLight

2種類を合わせて **最大16灯**。常設光源を優先するため、16灯を使い切るとエフェクトの一時的な閃光を追加する枠がなくなる。カメラの懐中電灯は別枠。影を有効にした場合、強さが正の最初の平行光源が広域と近距離のシャドウマップに使われる。点光源の影は生成しない。

| キー | 対象 | 型・範囲 | 省略時 | 意味 |
| --- | --- | --- | --- | --- |
| `color` | 両方 | RGB、各 0 以上 | `[1, 1, 1]` | 光の色。1 を超える値も可 |
| `intensity` | 両方 | 数値 0 以上 | `1` | 光の強さ |
| `diffuseOnly` | 両方 | 真偽値 | `false` | `true` で鏡面反射を抑え、拡散光だけを使う |
| `direction` | 平行光源のみ | ゼロでない3数値 | `[-0.5, -1, 0.5]` を正規化 | 光が進む方向。読み込み時に正規化 |
| `position` | 点光源のみ | 3数値 | `[0, 0, 0]` | 光源の位置 |
| `range` | 点光源のみ | 数値 0 より大きい | `10` | 光が届く距離 |

```json
{
    "type": "DirectionalLight",
    "direction": [0.5, -1, 0.45],
    "color": [1, 0.95, 0.9],
    "intensity": 0.96,
    "diffuseOnly": false
}
```

```json
{
    "type": "PointLight",
    "position": [0, 2, 1],
    "color": [1, 0.51, 0.22],
    "intensity": 1.25,
    "range": 6.5
}
```

<a id="effects"></a>
## 11. effects

モデル要素の中に入れるオブジェクト。`"scene": "effects"` を選ばなくても使える。

| キー | 型 | 省略時 | 発生条件 |
| --- | --- | --- | --- |
| `spawn` | 真偽値 | `false` | 初回更新で1回発生 |
| `contact` | 真偽値 | `false` | 2体の判定球が接触したときに発生。`true` なら自身の `radius` は正の値が必須 |
| `destroy` | 真偽値 | `false` | オブジェクトの破棄時に発生。自動削除の指定は含まない |
| `radius` | 有限の数値 0 以上 | `0` | ワールド単位の判定半径。0 は接触判定の対象外 |

接触する**両方**のモデルに正の `radius` を設定し、少なくとも片方で `contact` を有効にする。中心間距離が半径の合計以下になると発生し、離れてから再び触れるまで連続発生しない。`scale` に応じて半径は自動調整されない。プレイヤーの移動や着地の判定とは別に使われる。

```json
{
    "type": "PrimitiveModel",
    "model": "sphere",
    "position": [0, 0.5, 2],
    "effects": {
        "spawn": true,
        "contact": true,
        "destroy": true,
        "radius": 0.5
    }
}
```

この球と冒頭のキューブの接触を試すには、キューブにも `"effects": { "radius": 0.5 }` を追加し、W で球に向かって進む。

<a id="materials"></a>
## 12. FBX に付随する *.materials.json

このファイルは `objects` の外で管理する。必要な場合に FBX と同じ場所に同名で置く。例は [nyc.materials.json](../Assets/nyc/model/nyc.materials.json)。シーンと異なりコメントを含まない JSON で保存する。

```json
{
    "maxTextureSize": 1024,
    "matched": {
        "AirCond_011": "Aircos0011_M.jpg"
    },
    "substitutes": {}
}
```

| キー | 型・既定値 | 意味 |
| --- | --- | --- |
| `importYaw` | 数値、既定 `0` | FBX 読み込み時に Y 軸まわりに回転する角度（度）。kestrel と nightjar は 180 度補正済み。配置時の modelYaw は不要 |
| `excludeMeshNodes` | 文字列配列、既定 `[]` | 指定した FBX ノードのメッシュを読み込み対象から外す。名前は完全一致。子ノードの処理は継続する |
| `maxTextureSize` | 0～16384 の整数、既定 `0` | テクスチャの寸法上限。0 でデバイスの既定上限 |
| `maskMap` | 文字列、省略可 | 全マテリアル共通のマスク画像。R は金属度、G は環境遮蔽、A は滑らかさ（粗さは 1 − A）。B は未使用 |
| `matched` | オブジェクト、既定 `{}` | 基本色画像を取得できないマテリアル名と画像ファイル名の対応 |
| `substitutes` | オブジェクト、既定 `{}` | 代替画像の対応。同じマテリアル名には `matched` が優先 |

`sovereign` は FBX から基本色と法線を読み、[sovereign.materials.json](../Assets/sovereign/model/sovereign.materials.json) でマスクを指定する。法線も反映する配置例は `{"type":"Character","control":"none","model":"sovereign","modelType":"NormalMapModel","scale":0.01}`。

画像は対象アセットの `texture/` に置き、値にはディレクトリを含まない拡張子付きファイル名を書く。対応表からも画像を取得できなければ、モデル名に基づく画像検索を試みる。

<a id="errors"></a>
## 13. エラーと意図しない動作の確認

デバッグ出力の `objects[4]` は選択された配置ファイルの **5番目** の要素を示す。添字は 0 から始まる。シーンは要素を検証してから生成する。途中で読み込みに失敗すると、生成済みの要素も破棄対象になる。

| 症状・メッセージ | 確認する箇所 |
| --- | --- |
| SpaceWars でカーソルが動かせない | Alt を単独で押して離し、カーソル操作に切り替える |
| 敵機を追加できない | `flight` と `enemy` を `true`、`control` を `"program"` にし、重複しない `id` を付ける |
| 編集した配置が変わらない | 引数、`scene`、読み込み先のファイルを順に確認し、アプリを再起動する |
| `未知のキー`、`登録されていない type` | 大文字・小文字とキーの階層を確認する。`player` は Character の中、`contact` は effects の中 |
| `model` の指定エラー | 基本形状は `PrimitiveModel`、操作する箱は `Character` ＋ `cube`。光源・カメラ・空には `model` を書かない |
| 色でエラーが出る | グレーの単一数値を受け付けるのは `baseColor`。`color` と `fogColor` は RGB 配列にする |
| 生成に失敗する | リポジトリのルートから起動し、`git lfs pull` でアセットを取得したか、FBX・画像の配置、HLSL のコンパイル結果と頂点形式を確認する。まず `shader` を省略して既定値で試す |
| W でカメラだけ動く、Space で球が飛ぶ | 選択中の配置ファイルに `Camera` と `"player": true` のキャラクターを1体置く |
| キャラクターが落ち続ける | 足元の XZ 座標が床の範囲内か、床の上面より下に出現していないか確認する |
| キューブが半分埋まる | `PrimitiveModel` は中心、`Character` は足元が基準。一辺 1 の通常の箱を Y = 0 の床に置くなら中心を Y = 0.5 にする |
| 接触エフェクトが出ない | 両方の `radius` と少なくとも片方の `contact` を確認する |

### 実装の参照先

- [FrameOverlay.cpp](../../Source/Display/FrameOverlay.cpp) で設定パネルの調整範囲と飛行時の表示を確認できる。
- [Main.cpp](../../Source/Main.cpp) で型の登録、起動引数、デモ動作を確認できる。
- [SceneBuilder.cpp](../../Source/Scene/SceneBuilder.cpp) と [SceneBuilder.h](../../Source/Scene/SceneBuilder.h) にキーの検証、既定値、オブジェクト生成処理がある。
- [Character.cpp](../../Source/Scene/Character.cpp) に個体ごとの移動、接地、モーション更新がある。
- [CharacterController.cpp](../../Source/Scene/CharacterController.cpp) と [Camera.cpp](../../Source/Scene/Camera.cpp) に入力、追従、自由視点の処理がある。
- [ObjectManager.cpp](../../Source/Scene/ObjectManager.cpp) に FBX とマテリアルのパス解決、[EffectSystem.cpp](../../Source/Scene/EffectSystem.cpp) に接触判定がある。
