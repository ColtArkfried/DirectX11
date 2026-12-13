[README.md](https://github.com/user-attachments/files/36280363/README.md)
# DirectX11
C++を使ったDirectX11の描画処理
# DirectX 11 自作3Dエンジン

C++ と DirectX 11 で3Dエンジンを作っています。今は、霧の濃い夜の街を懐中電灯ひとつで歩く、ホラーゲームのような画づくりを試しています。

## 霧の街を歩く

起動時に `--city` を付けると、NYC のモデルを使った街のシーンが開きます。引数を省くと、塔とスカイボックスを配置したシーンになります。

WASD で移動、マウスの右ボタンを押しながら視点を回転します。街では F キーで懐中電灯を切り替えられます。

懐中電灯の光が壁に当たったときだけでなく、何もない道の先に向けたときにも、うっすら光の筋が見えるようにしました。[Lighting.hlsli](Shader/Lighting.hlsli) で視点からの距離と霧の濃さに応じて、光の色を少し足しています。

霧の濃さやライトの届く距離は [FogCity.json](Data/Json/FogCity.json) の `Camera` にまとめています。`fogDensity` を今の `0.072` から半分にして起動し直すと、遠くの建物の見え方を比べられます。

## ビルドと実行

Windows で Visual Studio の C++ ツールセット v145、Windows 10 SDK、NuGet CLI を使用します。構成は x64、C++20 です。

Developer PowerShell で `DirectX11.sln` のあるディレクトリに移動し、以下を実行します。

```powershell
nuget restore .\DirectX11.sln
msbuild .\DirectX11.sln /m /p:Configuration=Release /p:Platform=x64
.\x64\Release\DirectX11.exe --city
```

モデルとシェーダーは実行時に相対パスで読み込むので、起動時もこのディレクトリを使います。

Visual Studio から街を開く場合は、構成を `Release | x64` にして、プロジェクトの［プロパティ］→［デバッグ］→［コマンド引数］に `--city` を指定してください。

## 街のモデルの読み込みで時間がかかっていたところ

街のモデルを入れた当初は、Debug ビルドでシーンの読み込みに約52秒かかっていました。処理を区切って計測すると、そのうち約47秒を Assimp の読み込み処理が占めていました。

原因は、通常のテクスチャ描画でも法線マップ用の接線計算を Assimp に指定していたことです。[ObjectManager](Source/Scene/ObjectManager.h) で頂点型に `tangent` があるかをコンパイル時に判定し、必要なときだけ [Assimp に接線計算を指定する](Source/Scene/ObjectManager.cpp) ようにしました。

同じ開発環境で街のシーンを計測した結果です。

| x64 構成 | 変更前 | 変更後 |
| --- | ---: | ---: |
| Debug | 51.7 秒 | 9.2 秒 |
| Release | 6.3 秒 | 4.1 秒 |
