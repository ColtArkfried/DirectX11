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
    uint2 gLightPadding;
    float3 gEye;
    float gFogStart;
    float3 gFogColor;
    float gFogDensity;
    float3 gForward;
    float gFlashlightRange;
    float gFlashlightIntensity;
    float3 gReserved;
    LightData gLights[16];
};

// ワールド空間で拡散反射を計算する
float3 calculateLighting(float3 position, float3 normal)
{
    // 光源指定のない従来のシーンは固定の平行光と最低輝度を維持する
    if(gUseDefaultLight != 0)
    {
        float3 toLight = normalize(float3(0.5f, 1.0f, -0.5f));
        return max(dot(normal, toLight), 0.3f).xxx;
    }

    float3 result = float3(0.1f, 0.1f, 0.1f); // 環境光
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
        result += source.color * (source.intensity * attenuation * diffuse);
    }
    return result;
}


// 視線に追従する懐中電灯で照らした後、カメラからの距離に応じて霧を合成する
float3 shadeSurface(float3 albedo, float3 position, float3 normal)
{
    float3 lighting = calculateLighting(position, normal);
    float3 offset = position - gEye;
    float distanceToEye = length(offset);

    float3 mist = 0.0f;
    if(gFlashlightRange > 0.0f && distanceToEye < gFlashlightRange)
    {
        float3 ray = offset / max(distanceToEye, 1.0e-5f);
        // 中心から約12度までを明るくし、約22度で光が消えるようにする
        float cone = smoothstep(0.92718f, 0.97815f, dot(ray, gForward));
        float fade = 1.0f - distanceToEye / gFlashlightRange;
        float diffuse = saturate(dot(normal, -ray));
        float3 beam = float3(1.0f, 0.91f, 0.75f) * gFlashlightIntensity * cone;
        lighting += beam * diffuse * fade * fade;

        // 光が霧に当たって生じる淡い明るさを、光路長と残りの照射距離から近似する
        mist = beam * 0.08f * saturate(distanceToEye * gFogDensity) * fade;
    }

    // 指数二乗フォグ。近くの質感を残し、遠景は背景と同じ色に収束させる
    float opticalDepth = max(distanceToEye - gFogStart, 0.0f) * gFogDensity;
    float transmission = exp(-opticalDepth * opticalDepth);
    return lerp(gFogColor, albedo * lighting + mist, transmission);
}
