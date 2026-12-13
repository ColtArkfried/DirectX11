#include "Lighting.hlsli"

// ===================================================================
// ノーマルマップ付きモデル用シェーダー (NormalMapModel)
//   t0 : ディフューズ (TEX_DIFFUSE)
//   t2 : 法線マップ   (TEX_NORMAL)
//   法線マップの無いマテリアルでは t2 が空になる。その場合は頂点の法線をそのまま使う。
// ===================================================================

// 法線マップの緑(Y)の向き
//   0 : OpenGL形式 (Y+ が上向き)
//   1 : DirectX形式 (Y+ が下向き)
// 凹凸が逆に見える(凹むはずの所が出っ張って見える)場合は、切り替える
#define NORMAL_MAP_DIRECTX_STYLE 0

// ===================================================================
// 定数バッファ (C++側の DirectXManager::CONSTANT_BUFFER と同じ並び)
// ===================================================================
cbuffer ConstantBuffer : register(b0)
{
    matrix world;
    matrix view;
    matrix projection;
    float4 normalScale;
};

// テクスチャとサンプラー
Texture2D gDiffuse   : register(t0);
Texture2D gNormalMap : register(t2);
SamplerState gSampler : register(s0);

#ifdef SKINNED
cbuffer Bones : register(b1)
{
    matrix bones[96];
};
#endif

// 静的モデルとスキニングモデルで共通の頂点入力
struct VS_INPUT
{
    float3 position : POSITION;
    float3 normal   : NORMAL;
    float2 uv       : TEXCOORD0;
    float3 tangent  : TANGENT;
#ifdef SKINNED
    uint4 indices   : BLENDINDICES;
    float4 weights  : BLENDWEIGHT;
#endif
};

// 頂点シェーダー出力 / ピクセルシェーダー入力構造体
struct PS_INPUT
{
    float4 position : SV_POSITION;
    float3 worldPosition : TEXCOORD1;
    float3 normal   : NORMAL;     // ワールド空間
    float3 tangent  : TANGENT;    // ワールド空間
    float2 uv       : TEXCOORD0;
};

// ===================================================================
// 頂点シェーダー (VS_Main)
// ===================================================================
PS_INPUT VS_Main(VS_INPUT input)
{
    PS_INPUT output;
#ifdef SKINNED
    // 同じ頂点変形を通常描画・深度・影の全パスに適用する
    matrix skin = bones[input.indices.x] * input.weights.x
                + bones[input.indices.y] * input.weights.y
                + bones[input.indices.z] * input.weights.z
                + bones[input.indices.w] * input.weights.w;
    input.position = mul(float4(input.position, 1), skin).xyz;
    input.normal = mul(input.normal, (float3x3)skin);
    input.tangent = mul(input.tangent, (float3x3)skin);
#endif

    // 頂点位置の変換 (Local -> World -> View -> Projection)
    float4 worldPos = mul(float4(input.position, 1.0f), world);
    output.worldPosition = worldPos.xyz;
    float4 viewPos = mul(worldPos, view);
    output.position = mul(viewPos, projection);

    // 法線と接線をワールド空間へ
    output.normal = mul(input.normal * normalScale.xyz, (float3x3) world);
    output.tangent = mul(input.tangent, (float3x3) world);
    output.uv = input.uv;

    return output;
}

// ===================================================================
// ピクセルシェーダー (PS_Main)
// ===================================================================
float4 PS_Main(PS_INPUT input) : SV_TARGET
{
    float4 texColor = gDiffuse.Sample(gSampler, input.uv);
    float3 mapValue = gNormalMap.Sample(gSampler, input.uv).rgb;

    float3 N = normalize(input.normal);

    // 法線マップがある場合は、接線空間の法線をワールド空間へ変換して、Nを置き換える
    // (空のスロットから読むと 0 が返る。有効な法線マップの画素が 0 になることはない)
    if(any(mapValue))
    {
        // 0～1 を -1～1 に戻す
        float3 tn = mapValue * 2.0f - 1.0f;
#if NORMAL_MAP_DIRECTX_STYLE
        tn.y = -tn.y;
#endif

        // 補間で崩れた接線を、Nに直交するように直してから、従接線を求める
        float3 T = normalize(input.tangent - N * dot(N, input.tangent));
        float3 B = cross(N, T);

        // tn.x * T + tn.y * B + tn.z * N
        N = normalize(mul(tn, float3x3(T, B, N)));
    }
    float3 color = shadeSurface(texColor.rgb, input.worldPosition, N, input.position.xy);
    return float4(color, texColor.a);
}
