// DirectXManager::CONSTANT_BUFFER と同順。頂点とピクセルの両方で共有する
cbuffer ConstantBuffer : register(b0)
{
    matrix world;
    matrix view;
    matrix projection;
    float4 baseColor;
    float4 surface;
    float4 normalScale;
};

SamplerState gSampler : register(s0);
TextureCube<float4> gIrradiance : register(t7);
TextureCube<float4> gReflection : register(t8);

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
    uint gDiffuseOnlyMask;
    float3 gEye;
    float gFogStart;
    float3 gFogColor;
    float gFogDensity;
    float3 gForward;
    float gFlashlightRange;
    float gFlashlightIntensity;
    float3 gLampOrigin;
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

cbuffer NearShadowBuffer : register(b5)
{
    matrix gNearLightViewProjection;
    uint gNearLightNumber;
    float3 gNearPadding;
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

Texture2D<float> gNearShadowMap : register(t12);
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

// 両方の正射影は奥行きが幅の2倍で解像度も同一。受光面の傾きを共有できる
float directionalShadow(float3 position, float3 normal)
{
    uint width, height;
    gShadowMap.GetDimensions(width, height);
    float3 n = mul(normal, (float3x3)gLightViewProjection);
    float2 slope = float2(-n.x, n.y) * sign(n.z) / max(abs(n.z), 0.00001f);
    slope = clamp(slope * 0.125f / float2(width, height), -0.0008f, 0.0008f);

    float3 local = mul(float4(position, 1), gNearLightViewProjection).xyz;
    float edge = max(max(abs(local.x), abs(local.y)), abs(local.z * 2 - 1));
    float blend = gNearLightNumber == gShadowLightNumber ? smoothstep(0.72f, 0.9f, edge) : 1;
    float closeShadow = 1;
    if(blend < 1)
    {
        closeShadow = shadowVisibility(gNearShadowMap, local, 0.00003f, slope);
    }
    float wideShadow = 1;
    if(blend > 0)
    {
        float3 clip = mul(float4(position, 1), gLightViewProjection).xyz;
        wideShadow = shadowVisibility(gShadowMap, clip, 0.00003f, slope);
    }
    return lerp(closeShadow, wideShadow, blend);
}

struct Material
{
    float3 diffuse;
    float3 f0;
    float roughness;
};

// Cook-Torrance。GGX の法線分布と高さ相関を考慮した Smith の可視性項
float3 directLight(Material m, float3 n, float3 v, float3 l)
{
    float nl = saturate(dot(n, l));
    if(nl <= 0) return 0;
    float nv = max(saturate(dot(n, v)), 0.0001f);
    float3 h = (v + l) / max(length(v + l), 0.00001f);
    float nh = saturate(dot(n, h));
    float a = m.roughness * m.roughness;
    float a2 = a * a;
    float d = (1 - nh * nh) + nh * nh * a2;
    float distribution = a2 / (3.14159265f * d * d);
    float visibility = 0.5f / (nl * sqrt(nv * nv * (1 - a2) + a2)
        + nv * sqrt(nl * nl * (1 - a2) + a2));
    float3 f = m.f0 + (1 - m.f0) * pow(1 - saturate(dot(h, v)), 5);
    return nl * ((1 - f) * m.diffuse / 3.14159265f + f * distribution * visibility);
}

struct SurfaceOutput
{
    float4 color : SV_Target0;
    float4 normalRoughness : SV_Target1;
    float4 specularWeight : SV_Target2;
};

float3 environmentReflection(float3 direction, float roughness)
{
    uint width, height;
    gReflection.GetDimensions(width, height);
    if(width == 0) return 0.1f;
    return gReflection.SampleLevel(gSampler, direction, roughness * 4).rgb;
}

float3 environmentLight(Material m, float3 n, float3 v, out float3 specular)
{
    float nv = saturate(dot(n, v));
    float3 irradiance = gIrradiance.SampleLevel(gSampler, n, 0).rgb;
    float3 reflection = environmentReflection(reflect(-v, n), m.roughness);
    uint width, height;
    gIrradiance.GetDimensions(width, height);
    if(width == 0) irradiance = 0.1f;

    // 分割和近似の BRDF 積分を Lazarov の近似式で評価する
    float4 r = m.roughness * float4(-1, -0.0275f, -0.572f, 0.022f) + float4(1, 0.0425f, 1.04f, -0.04f);
    float a = min(r.x * r.x, exp2(-9.28f * nv)) * r.x + r.y;
    float2 ab = float2(-1.04f, 1.04f) * a + r.zw;
    specular = saturate(m.f0 * ab.x + ab.y);
    return irradiance * m.diffuse * (1 - specular) + reflection * specular;
}

float3 calculateLighting(Material m, float3 position, float3 normal, float3 v, float ao, out float3 specular)
{
    float3 result = environmentLight(m, normal, v, specular) * ao;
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
            attenuation *= directionalShadow(position, normal);
        }
        // 補助光は拡散成分だけを加え、金属面や光沢床に光源像を作らない
        float3 response = (gDiffuseOnlyMask & (1u << i)) != 0
            ? m.diffuse * (1 - m.f0) * (diffuse / 3.14159265f)
            : directLight(m, normal, v, toLight);
        result += source.color * (source.intensity * attenuation) * response;
    }
    // 光源指定のない従来のシーンは固定の平行光を使う
    if(gUseDefaultLight != 0)
    {
        float3 toLight = normalize(float3(0.5f, 1.0f, -0.5f));
        result += directLight(m, normal, v, toLight);
    }

    return result;
}


// 懐中電灯で照らした後、カメラからの距離に応じて霧を合成する
SurfaceOutput shadeSurface(float3 albedo, float3 position, float3 normal, float2 pixel, float3 properties)
{
    float ao = 1.0f;
    if(gUseAO != 0) ao = ambientVisibility(pixel, position, normal);
    ao *= properties.z;
    albedo *= baseColor.rgb;
    Material m;
    m.diffuse = albedo * (1 - properties.y);
    m.f0 = lerp(0.04f, albedo, properties.y);
    m.roughness = max(properties.x, 0.06f);
    float3 v = normalize(gEye - position);
    float3 specular;
    float3 lighting = calculateLighting(m, position, normal, v, ao, specular);
    float3 offset = position - gEye;
    float distanceToEye = length(offset);

    float3 mist = 0.0f;
    if(gFlashlightRange > 0.0f)
    {
        float3 ray = position - (gFlashShadow != 0 ? gFlashOrigin : gLampOrigin);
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
        lighting += beam * directLight(m, normal, v, -ray) * fade * fade * visibility;

        // 光が霧に当たって生じる淡い明るさを、光路長と残りの照射距離から近似する
        mist = beam * 0.08f * saturate(distanceToEye * gFogDensity) * fade;
    }

    // 指数二乗フォグ。近くの質感を残し、遠景は背景と同じ色に収束させる
    float opticalDepth = max(distanceToEye - gFogStart, 0.0f) * gFogDensity;
    float transmission = exp(-opticalDepth * opticalDepth);
    SurfaceOutput output;
    output.color = float4(lerp(gFogColor, lighting + mist, transmission), 1);
    output.normalRoughness = float4(mul(normal, (float3x3)gView), m.roughness);
    output.specularWeight = float4(specular * (ao * transmission), 1);
    return output;
}

SurfaceOutput shadeSurface(float3 albedo, float3 position, float3 normal, float2 pixel)
{
    return shadeSurface(albedo, position, normal, pixel, float3(surface.xy, 1));
}

Texture2D<float4> gMaterialMask : register(t13);

SurfaceOutput shadeTexturedSurface(float3 albedo, float3 position, float3 normal, float2 pixel, float2 uv)
{
    // 未設定のスロットは幅が 0 になる。マスクなしでは従来の材質値を使う
    uint width, height;
    gMaterialMask.GetDimensions(width, height);
    float3 properties = float3(surface.xy, 1);
    if(width > 0)
    {
        float4 mask = gMaterialMask.Sample(gSampler, uv);
        properties = float3(1 - mask.a, mask.r, mask.g);
    }
    return shadeSurface(albedo, position, normal, pixel, properties);
}
