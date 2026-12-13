// ===================================================================
// ノーマルマップ付きモデル用シェーダー (NormalMapModel)
//   t0 : ディフューズ (TEX_DIFFUSE)
//   t2 : 法線マップ   (TEX_NORMAL)
//   法線マップの無いマテリアルでは t2 が空になる。その場合は頂点の法線をそのまま使う。
// ===================================================================

// ===================================================================
// 定数バッファ (C++側の DirectXManager::CONSTANT_BUFFER と同じ並び)
// ===================================================================
cbuffer ConstantBuffer : register(b0)
{
    matrix world;
    matrix view;
    matrix projection;
    float4 light;   // このシェーダーでは使わない
};

// テクスチャとサンプラー
TextureCube  gCubeMap : register(t0);
SamplerState gSampler : register(s0);

// 頂点シェーダー入力構造体
struct VS_INPUT
{
    float3 position : POSITION;
};

// 頂点シェーダー出力 / ピクセルシェーダー入力構造体
struct PS_INPUT
{
    float4 posH : SV_POSITION;
    float3 dir  : TEXCOORD0;
};

// ===================================================================
// 頂点シェーダー (VS_Main)
// ===================================================================
PS_INPUT VS_Main(VS_INPUT input)
{
    PS_INPUT output;

    // 立方体のローカル座標をそのままキューブマップのサンプリング方向として使う
    output.dir = input.position;

    float4 worldPos = mul(float4(input.position, 1.0f), world);
    float4 viewPos = mul(worldPos, view);
    output.posH = mul(viewPos, projection);

    // 深度バッファの最奥（z = w）に張り付かせる場合は必要に応じて調整する
    output.posH.z = output.posH.w;

    return output;
}

// ===================================================================
// ピクセルシェーダー (PS_Main)
// ===================================================================
float4 PS_Main(PS_INPUT input) : SV_TARGET
{
    float3 dir = normalize(input.dir);
    return gCubeMap.Sample(gSampler, dir);
}
