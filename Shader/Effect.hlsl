cbuffer CameraBuffer : register(b0)
{
    matrix view;
    matrix projection;
};

struct Vertex
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    float4 color : COLOR0;
};

// 視点に正対する四角形をインスタンスごとに展開する
Vertex VS_Main(float4 center : POSITION, float4 color : COLOR0, uint id : SV_VertexID)
{
    static const float2 corners[6] =
    {
        float2(-1, 1), float2(1, 1), float2(-1, -1),
        float2(-1, -1), float2(1, 1), float2(1, -1)
    };
    Vertex v;
    v.uv = corners[id];
    float4 eye = mul(float4(center.xyz, 1), view);
    eye.xy += v.uv * center.w;
    v.position = mul(eye, projection);
    v.color = color;
    return v;
}

float4 PS_Main(Vertex input) : SV_TARGET
{
    float r2 = dot(input.uv, input.uv);
    float glow = saturate(1.0f - r2);
    float core = exp2(-16.0f * r2);
    float3 color = input.color.rgb * glow * glow + core * 0.65f;
    return float4(color * input.color.a, 0.0f);
}
