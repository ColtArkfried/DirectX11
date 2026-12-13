// LightBuffer.cpp の LIGHT_DATA、LIGHT_BUFFER と同じ順序で受け取る
struct LightData
{
    float3 directionOrPosition;
    float range;
    float3 color;
    float intensity;
};

cbuffer LightBuffer : register(b2)
{
    uint gLightCount;
    uint gUseDefaultLight;
    uint gUseAO;
    uint gLightPadding;
    float3 gEye;
    float gFogStart;
    float3 gFogColor;
    float gFogDensity;
    float3 gForward;
    float gFlashlightRange;
    float gFlashlightIntensity;
    float3 gReserved;
    matrix gView;
    float4 gProjection;
    LightData gLights[16];
};

cbuffer ShadowBuffer : register(b3)
{
    matrix gLightViewProjection;
    uint gShadowLightNumber;
    float3 gShadowPadding;
};

cbuffer FlashlightBuffer : register(b4)
{
    matrix gFlashProjection;
    uint gFlashShadow;
    float3 gFlashOrigin;
};

Texture2D<float> gFlashMap : register(t5);
Texture2D<float> gCameraDepth : register(t6);

// カメラ空間で近傍の面が占める立体角を近似する
float ambientVisibility(float2 pixel, float3 position, float3 normal)
{
    uint width, height;
    gCameraDepth.GetDimensions(width, height);
    float2 size = float2(width, height);
    float3 center = mul(float4(position, 1.0f), gView).xyz;
    float3 n = mul(normal, (float3x3)gView);
    const float radius = 0.75f;
    float pixels = min(96.0f, radius * height * gProjection.y * 0.5f / max(center.z, 0.001f));
    float sum = 0.0f;

    // 螺旋状に配置したサンプルを距離と面の向きで重み付けする
    [unroll]
    for(int i = 0; i < 16; ++i)
    {
        float angle = i * 2.399963f;
        float2 dir = float2(cos(angle), sin(angle));
        float2 samplePixel = floor(pixel + dir * ((i + 1) * pixels / 16.0f));
        if(any(samplePixel < 0.0f) || any(samplePixel >= size)) continue;

        float depth = gCameraDepth.Load(int3(samplePixel, 0));
        if(depth >= 1.0f) continue;
        float z = gProjection.w / (depth - gProjection.z);
        float2 ndc = ((samplePixel + 0.5f) / size - 0.5f) * float2(2.0f, -2.0f);
        float3 delta = float3(ndc * z / gProjection.xy, z) - center;
        float d2 = dot(delta, delta);
        float cosine = dot(n, delta) * rsqrt(max(d2, 0.00001f));
        sum += saturate(cosine - 0.08f) * saturate(1.0f - d2 / (radius * radius));
    }
    return max(0.25f, 1.0f - sum * (2.4f / 16.0f));
}

Texture2D<float> gShadowMap : register(t4);
SamplerComparisonState gShadowSampler : register(s1);

// 透視除算後のライト空間からテクスチャ座標へ変換する
float shadowVisibility(Texture2D<float> map, float3 clip, float bias, float2 slope)
{
    float2 uv = clip.xy * float2(0.5f, -0.5f) + 0.5f;
    float edge = max(abs(clip.x), abs(clip.y));
    float result = 1.0f;
    if(edge < 1.0f && clip.z > 0.0f && clip.z < 1.0f)
    {
        // 比較結果を近傍 3×3 で平均し、描画範囲の端では徐々に影を消す
        float visibility = 0.0f;
        [unroll]
        for(int y = -1; y <= 1; ++y)
        {
            [unroll]
            for(int x = -1; x <= 1; ++x)
            {
                float depth = clip.z + dot(slope, float2(x, y));
                visibility += map.SampleCmpLevelZero(gShadowSampler, uv, depth - bias, int2(x, y));
            }
        }
        result = lerp(visibility / 9.0f, 1.0f, smoothstep(0.9f, 1.0f, edge));
    }
    return result;
}

// ワールド空間で拡散反射を計算する
float3 calculateLighting(float3 position, float3 normal, float ao)
{
    float3 result = float3(0.1f, 0.1f, 0.1f) * ao; // 環境光
    for(uint i = 0; i < gLightCount; ++i)
    {
        LightData source = gLights[i];
        float3 toLight = source.directionOrPosition;
        float attenuation = 1.0f;

        // 平行光源は距離に依存しない。点光源は範囲の端で滑らかにゼロになる
        if(source.range > 0.0f)
        {
            float3 offset = source.directionOrPosition - position;
            float distanceToLight = length(offset);
            if(distanceToLight >= source.range) continue;

            toLight = offset / max(distanceToLight, 1.0e-6f);
            float falloff = 1.0f - distanceToLight / source.range;
            attenuation = falloff * falloff;
        }

        float diffuse = saturate(dot(normal, toLight));
        if(i + 1 == gShadowLightNumber && diffuse > 0.0f)
        {
            float3 clip = mul(float4(position, 1.0f), gLightViewProjection).xyz;
            // 平行光の比較位置を受光面に沿わせ、斜面に現れる縞を抑える
            uint width, height;
            gShadowMap.GetDimensions(width, height);
            float3 n = mul(normal, (float3x3)gLightViewProjection);
            float2 slope = float2(-n.x, n.y) * sign(n.z) / max(abs(n.z), 0.00001f);
            // 正射影の奥行き範囲は幅の2倍。法線と座標のスケール差を補正する
            slope = clamp(slope * 0.125f / float2(width, height), -0.0008f, 0.0008f);
            attenuation *= shadowVisibility(gShadowMap, clip, 0.00003f, slope);
        }
        result += source.color * (source.intensity * attenuation * diffuse);
    }
    // 光源指定のない従来のシーンは固定の平行光と最低輝度を維持する
    if(gUseDefaultLight != 0)
    {
        float3 toLight = normalize(float3(0.5f, 1.0f, -0.5f));
        result = max(dot(normal, toLight), 0.3f * ao).xxx;
    }

    return result;
}


// 視線に追従する懐中電灯で照らした後、カメラからの距離に応じて霧を合成する
float3 shadeSurface(float3 albedo, float3 position, float3 normal, float2 pixel)
{
    float ao = 1.0f;
    if(gUseAO != 0) ao = ambientVisibility(pixel, position, normal);
    float3 lighting = calculateLighting(position, normal, ao);
    float3 offset = position - gEye;
    float distanceToEye = length(offset);

    float3 mist = 0.0f;
    if(gFlashlightRange > 0.0f)
    {
        float3 ray = position - (gFlashShadow != 0 ? gFlashOrigin : gEye);
        float distanceToLamp = max(length(ray), 1.0e-5f);
        ray /= distanceToLamp;
        float4 clip = mul(float4(position, 1.0f), gFlashProjection);
        float alignment = gFlashShadow != 0 ? clip.w / distanceToLamp : dot(ray, gForward);
        float cone = smoothstep(0.92718f, 0.97815f, alignment);
        float fade = saturate(1.0f - distanceToLamp / gFlashlightRange);
        float diffuse = saturate(dot(normal, -ray));
        float3 beam = float3(1.0f, 0.91f, 0.75f) * gFlashlightIntensity * cone;
        float visibility = 1.0f;
        if(gFlashShadow != 0 && cone * fade * diffuse > 0.0f && clip.w > 0.0f)
        {
            visibility = shadowVisibility(gFlashMap, clip.xyz / clip.w, 0.000002f, float2(0, 0));
        }
        lighting += beam * diffuse * fade * fade * visibility;

        // 光が霧に当たって生じる淡い明るさを、光路長と残りの照射距離から近似する
        mist = beam * 0.08f * saturate(distanceToEye * gFogDensity) * fade;
    }

    // 指数二乗フォグ。近くの質感を残し、遠景は背景と同じ色に収束させる
    float opticalDepth = max(distanceToEye - gFogStart, 0.0f) * gFogDensity;
    float transmission = exp(-opticalDepth * opticalDepth);
    return lerp(gFogColor, albedo * lighting + mist, transmission);
}
