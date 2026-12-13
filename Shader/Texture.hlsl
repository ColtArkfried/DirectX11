#include "Lighting.hlsli"

#include "ModelVertex.hlsli"

// テクスチャとサンプラー
Texture2D gTexture : register(t0);
SamplerState gSampler : register(s0);

// ===================================================================
// ピクセルシェーダー (PS_Main) 
// ===================================================================
float4 PS_Main(PS_INPUT input) : SV_TARGET
{
    float4 texColor = gTexture.Sample(gSampler, input.uv);
    float3 N = normalize(input.normal);
    float3 color = shadeSurface(texColor.rgb, input.worldPosition, N, input.position.xy);
    return float4(color, texColor.a);
}
