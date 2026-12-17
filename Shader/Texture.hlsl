#include "Lighting.hlsli"

#include "ModelVertex.hlsli"

// テクスチャとサンプラー
Texture2D gTexture : register(t0);

// ===================================================================
// ピクセルシェーダー (PS_Main) 
// ===================================================================
SurfaceOutput PS_Main(PS_INPUT input)
{
    float4 texColor = gTexture.Sample(gSampler, input.uv);
    float3 N = normalize(input.normal);
    SurfaceOutput output = shadeTexturedSurface(texColor.rgb, input.worldPosition, N, input.position.xy, input.uv);
    output.color.a = texColor.a;
    return output;
}
