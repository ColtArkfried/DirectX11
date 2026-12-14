#include "Lighting.hlsli"

Texture2D<float4> sceneColor : register(t9);
Texture2D<float4> normalRoughness : register(t10);
Texture2D<float4> specularWeight : register(t11);

// カメラ空間のZと深度バッファを同じ単位で比較する
float viewDepth(int2 pixel)
{
    float depth = gCameraDepth.Load(int3(pixel, 0));
    return gProjection.w / (depth - gProjection.z);
}

float2 projectUV(float3 p)
{
    return 0.5f + p.xy * gProjection.xy * float2(0.5f, -0.5f) / p.z;
}

// 近距離を細かく進み、深度を横切った区間だけ二分探索する
float traceReflection(float3 origin, float3 ray, float2 size, out float2 hitUV)
{
    hitUV = 0;
    float previous = 0;
    float distanceAlong = max(0.04f, origin.z * 0.006f);
    [loop]
    for(int i = 0; i < 56 && distanceAlong < 24; ++i)
    {
        float3 p = origin + ray * distanceAlong;
        if(p.z <= 0.1f) break;
        float2 uv = projectUV(p);
        if(any(uv <= 0) || any(uv >= 1)) break;
        if(p.z >= viewDepth(int2(uv * size)))
        {
            [unroll]
            for(int j = 0; j < 6; ++j)
            {
                float mid = (previous + distanceAlong) * 0.5f;
                float3 q = origin + ray * mid;
                if(q.z >= viewDepth(int2(projectUV(q) * size))) distanceAlong = mid;
                else previous = mid;
            }
            p = origin + ray * distanceAlong;
            hitUV = projectUV(p);
            int2 pixel = int2(hitUV * size);
            float gap = p.z - viewDepth(pixel);
            float3 hitNormal = normalRoughness.Load(int3(pixel, 0)).xyz;
            // 輪郭の奥へ抜けたレイ、裏面、画面端では環境マップへ戻す
            float2 edge = min(hitUV, 1 - hitUV);
            float confidence = smoothstep(0, 0.06f, min(edge.x, edge.y));
            confidence *= 1 - smoothstep(0.04f, 0.12f + 0.01f * p.z, abs(gap));
            confidence *= smoothstep(0, 0.18f, -dot(hitNormal, ray));
            return confidence * (1 - smoothstep(14, 24, distanceAlong));
        }
        previous = distanceAlong;
        distanceAlong = distanceAlong * 1.085f + 0.022f;
    }
    return 0;
}

float4 PS_Main(float4 position : SV_Position) : SV_Target
{
    int3 pixel = int3(position.xy, 0);
    float4 scene = sceneColor.Load(pixel);
    float4 weight = specularWeight.Load(pixel);
    float4 data = normalRoughness.Load(pixel);
    if(!gUseAO || weight.a < 0.99f || data.w >= 0.6f || dot(data.xyz, data.xyz) < 0.8f) return scene;

    uint width, height;
    sceneColor.GetDimensions(width, height);
    float2 size = float2(width, height);
    float2 uv = position.xy / size;
    float3 incident = float3((uv - 0.5f) * float2(2, -2) / gProjection.xy, 1);
    float3 p = incident * viewDepth(pixel.xy);
    float3 n = normalize(data.xyz);
    float3 ray = reflect(normalize(incident), n);
    float2 hitUV;
    float confidence = traceReflection(p + n * max(0.012f, p.z * 0.002f), ray, size, hitUV);
    if(confidence <= 0) return scene;

    // 粗さと反射距離に応じて反射像をぼかす
    float radius = min(4, data.w * data.w * length((hitUV - uv) * size) * 0.12f);
    float2 dx = float2(radius / width, 0);
    float2 dy = float2(0, radius / height);
    float2 margin = (radius + 1) / size;
    hitUV = clamp(hitUV, margin, 1 - margin);
    float3 reflected = sceneColor.SampleLevel(gSampler, hitUV, 0).rgb * 0.4f;
    reflected += 0.15f * (sceneColor.SampleLevel(gSampler, hitUV + dx, 0).rgb
        + sceneColor.SampleLevel(gSampler, hitUV - dx, 0).rgb
        + sceneColor.SampleLevel(gSampler, hitUV + dy, 0).rgb
        + sceneColor.SampleLevel(gSampler, hitUV - dy, 0).rgb);

    // 直接光と拡散反射を残し、鏡面IBLの寄与分だけを置換する
    float3 environment = environmentReflection(mul(ray, (float3x3)gView), data.w);
    confidence *= 1 - smoothstep(0.18f, 0.6f, data.w);
    scene.rgb = max(0, scene.rgb + (reflected - environment) * weight.rgb * confidence);
    return scene;
}
