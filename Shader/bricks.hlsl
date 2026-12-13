// ParallaxMapping.hlsl
// Parallax Occlusion Mapping (POM) shader for ParallaxModel.
//
// Texture slots (same as Ark::Scene::TEXTURE_TYPE)
//   t0 : diffuse
//   t2 : normal map (RGB = tangent-space normal, A = HEIGHT, 1 = high / 0 = low)
//   t3 : specular map (R channel, optional)
// Constant buffers
//   b0 : world / view / projection / light  (DirectXManager::CONSTANT_BUFFER, VS)
//   b1 : parallax parameters                (ParallaxModel::PARAMS, PS)
//
// If the normal map has no alpha channel (alpha = 1 everywhere), the height is flat
// and the result is plain normal mapping. If there is no normal map at all, the
// surface is drawn with its geometric normal and no parallax.

// ---- tuning switches ------------------------------------------------------
// Set to -1.0f if the normal map looks lit from the wrong side in the V direction
// (the bitangent comes out reversed for your model / export settings).
#define BITANGENT_SIGN   1.0f
// Set to 1 if the normal map is OpenGL style (green channel points up).
#define NORMAL_FLIP_Y    0
// Hard upper bound of the ray-march loop (must be >= ParallaxModel max layers).
#define MAX_LAYER_LIMIT  64
// Light used when CONSTANT_BUFFER::light is all zero (direction TOWARD the light).
#define DEFAULT_TO_LIGHT float3(-0.4f, 0.8f, -0.5f)
#define AMBIENT          0.25f
#define SPECULAR_POWER   32.0f

cbuffer CB_Object : register(b0)
{
    matrix gWorld;
    matrix gView;
    matrix gProjection;
    float4 gLight; // xyz = direction the light travels (zero = use default)
};

cbuffer CB_Parallax : register(b1)
{
    float gHeightScale; // depth of the effect in UV units (0.02 - 0.08)
    float gMinLayers; // ray-march layers when looking straight at the surface
    float gMaxLayers; // ray-march layers at grazing angles
    float gPad;
};

Texture2D gTexDiffuse : register(t0);
Texture2D gTexNormal : register(t2);
Texture2D gTexSpecular : register(t3);
SamplerState gSampler : register(s0);

struct VS_INPUT
{
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
    float3 tangent : TANGENT;
};

struct VS_OUTPUT
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float3 viewTS : TEXCOORD1; // surface -> eye, tangent space
    float3 lightTS : TEXCOORD2; // surface -> light, tangent space
};

//-------------------------------------------------------------------
// Vertex shader
//-------------------------------------------------------------------
VS_OUTPUT VS_Main(VS_INPUT input)
{
    VS_OUTPUT o;

    float4 worldPos = mul(float4(input.position, 1.0f), gWorld);
    o.position = mul(mul(worldPos, gView), gProjection);
    o.uv = input.uv;

    // Tangent frame in world space (non-uniform scale is not handled exactly)
    float3 N = normalize(mul(input.normal, (float3x3) gWorld));
    float3 T = mul(input.tangent, (float3x3) gWorld);
    T = normalize(T - N * dot(N, T)); // re-orthogonalize
    float3 B = cross(N, T) * BITANGENT_SIGN;
    float3x3 TBN = float3x3(T, B, N); // rows = T, B, N : world -> tangent via mul(TBN, v)

    // Camera position from the view matrix (view = [R | t], eye = -R * t)
    float3 eye = -mul((float3x3) gView, gView[3].xyz);
    o.viewTS = mul(TBN, eye - worldPos.xyz);

    float3 toLight = (dot(gLight.xyz, gLight.xyz) > 0.0f) ? normalize(-gLight.xyz)
                                                          : normalize(DEFAULT_TO_LIGHT);
    o.lightTS = mul(TBN, toLight);

    return o;
}

//-------------------------------------------------------------------
// Parallax occlusion mapping
//-------------------------------------------------------------------
float SampleDepth(float2 uv, float2 dx, float2 dy)
{
    // depth = 1 - height (0 = surface level, 1 = deepest)
    return 1.0f - gTexNormal.SampleGrad(gSampler, uv, dx, dy).a;
}

float2 ParallaxOcclusionUV(float2 uv, float3 V, float2 dx, float2 dy)
{
    // More layers at grazing angles (V.z small), fewer when looking straight on
    float numLayers = clamp(lerp(gMaxLayers, gMinLayers, saturate(V.z)), 1.0f, (float) MAX_LAYER_LIMIT);
    float layerDepth = 1.0f / numLayers;

    // UV shift over the full depth range, split per layer
    float2 delta = (V.xy / max(V.z, 0.05f)) * gHeightScale / numLayers;

    float2 curUV = uv;
    float curLayerDepth = 0.0f;
    float curDepth = SampleDepth(curUV, dx, dy);

    // Walk down until the ray goes below the height field
    [loop]
    for (int i = 0; i < MAX_LAYER_LIMIT; ++i)
    {
        if (curLayerDepth >= curDepth)
            break;

        curUV -= delta;
        curDepth = SampleDepth(curUV, dx, dy);
        curLayerDepth += layerDepth;
    }

    // Interpolate between the last two samples for a smooth result
    float2 prevUV = curUV + delta;
    float after = curDepth - curLayerDepth;
    float before = SampleDepth(prevUV, dx, dy) - (curLayerDepth - layerDepth);
    float w = after / min(after - before, -0.00001f); // after <= 0 < before in the hit case
    w = saturate(w);

    return lerp(curUV, prevUV, w);
}

//-------------------------------------------------------------------
// Pixel shader
//-------------------------------------------------------------------
float4 PS_Main(VS_OUTPUT input) : SV_TARGET
{
    // Gradients are taken once, outside any branch / loop
    float2 dx = ddx(input.uv);
    float2 dy = ddy(input.uv);

    float3 V = normalize(input.viewTS);
    float3 L = normalize(input.lightTS);

    // An unbound texture reads as all zero -> treat as "no normal map"
    float4 nSample = gTexNormal.SampleGrad(gSampler, input.uv, dx, dy);
    bool hasNormalMap = any(nSample.rgb);

    float2 uv = input.uv;
    float3 N = float3(0.0f, 0.0f, 1.0f);

    if (hasNormalMap)
    {
        uv = ParallaxOcclusionUV(input.uv, V, dx, dy);

        float3 n = gTexNormal.SampleGrad(gSampler, uv, dx, dy).rgb * 2.0f - 1.0f;
#if NORMAL_FLIP_Y
        n.y = -n.y;
#endif
        N = normalize(n);
    }

    float4 diffuse = gTexDiffuse.SampleGrad(gSampler, uv, dx, dy);
    float specMask = gTexSpecular.SampleGrad(gSampler, uv, dx, dy).r;

    float ndl = saturate(dot(N, L));
    float3 H = normalize(L + V);
    float spec = pow(saturate(dot(N, H)), SPECULAR_POWER) * specMask * (ndl > 0.0f ? 1.0f : 0.0f);

    float3 color = diffuse.rgb * (AMBIENT + (1.0f - AMBIENT) * ndl) + spec.xxx;
    return float4(color, diffuse.a);
}
