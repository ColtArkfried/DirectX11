Texture2D<float4> source : register(t0);
Texture2D<float4> glow : register(t1);
SamplerState linearClamp : register(s0);

struct Vertex
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

// 頂点バッファを使わず、画面を覆う三角形を生成する
Vertex VS_Main(uint id : SV_VertexID)
{
    Vertex v;
    v.uv = float2((id << 1) & 2, id & 2);
    v.position = float4(v.uv * float2(2, -2) + float2(-1, 1), 0, 1);
    return v;
}

// 白い床を光らせず、細い火花の高輝度成分を縮小前に取り出す
float4 Extract(Vertex v) : SV_TARGET
{
    int2 origin = int2(v.position.xy) * 4;
    float3 sum = 0;
    [unroll]
    for(int y = 0; y < 4; ++y)
    {
        [unroll]
        for(int x = 0; x < 4; ++x)
        {
            float3 c = source.Load(int3(origin + int2(x, y), 0)).rgb;
            float peak = max(c.r, max(c.g, c.b));
            sum += c * saturate((peak - 1.02f) / max(peak, 0.001f));
        }
    }
    return float4(sum / 16.0f, 1);
}

// 線形補間を使い、対称な9点のガウスぼかしを5回の参照で行う
float4 blur(float2 uv, float2 axis)
{
    uint width, height;
    source.GetDimensions(width, height);
    float2 stepUV = axis / float2(width, height);
    float4 result = source.Sample(linearClamp, uv) * 0.227027f;
    result += (source.Sample(linearClamp, uv + stepUV * 1.384615f)
             + source.Sample(linearClamp, uv - stepUV * 1.384615f)) * 0.316216f;
    result += (source.Sample(linearClamp, uv + stepUV * 3.230769f)
             + source.Sample(linearClamp, uv - stepUV * 3.230769f)) * 0.070270f;
    return result;
}

float4 Horizontal(Vertex v) : SV_TARGET
{
    return blur(v.uv, float2(1, 0));
}

float4 Vertical(Vertex v) : SV_TARGET
{
    return blur(v.uv, float2(0, 1));
}

// ブルームの有無にかかわらず、HDR 合成後に明部を圧縮して sRGB に変換する
float4 displayColor(float3 color)
{
    float3 x = clamp(color, 0, 65504);
    x = saturate(x * (2.51f * x + 0.03f) / (x * (2.43f * x + 0.59f) + 0.14f));
    return float4(lerp(12.92f * x, 1.055f * pow(x, 1.0f / 2.4f) - 0.055f, step(0.0031308f, x)), 1);
}

float4 Combine(Vertex v) : SV_TARGET
{
    float3 scene = source.Load(int3(v.position.xy, 0)).rgb;
    float3 halo = glow.Sample(linearClamp, v.uv).rgb;
    return displayColor(scene + halo * 0.55f);
}

float4 CopyScene(Vertex v) : SV_TARGET
{
    return displayColor(source.Load(int3(v.position.xy, 0)).rgb);
}
