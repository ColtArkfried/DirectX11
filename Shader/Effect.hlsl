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
    nointerpolation float spark : TEXCOORD1;
};

// 視点に正対する四角形をインスタンスごとに展開する
Vertex VS_Main(float4 center : POSITION, float4 color : COLOR0, float4 motion : TEXCOORD0, uint id : SV_VertexID)
{
    static const float2 corners[6] =
    {
        float2(-1, 1), float2(1, 1), float2(-1, -1),
        float2(-1, -1), float2(1, 1), float2(1, -1)
    };
    Vertex v;
    v.uv = corners[id];
    float4 eye = mul(float4(center.xyz, 1), view);
    v.spark = motion.w;
    if(motion.w > 0.0f)
    {
        // 奥行きによる見かけの移動も含め、進行方向の後ろに光跡を伸ばす
        float3 velocity = mul(motion.xyz, (float3x3)view);
        float2 trail = (velocity.xy - eye.xy * velocity.z / max(eye.z, 0.1f)) * motion.w;
        float len = length(trail);
        float2 axis = len > 0.00001f ? trail / len : float2(1, 0);
        float2 side = float2(-axis.y, axis.x);
        float width = max(center.w * 0.62f, eye.z * 0.0013f);
        eye.xy += axis * (v.uv.x * width - (1.0f - v.uv.x) * len * 0.5f)
                + side * v.uv.y * width;
    }
    else
    {
        eye.xy += v.uv * center.w;
    }
    v.position = mul(eye, projection);
    v.color = color;
    return v;
}

float4 PS_Main(Vertex input) : SV_TARGET
{
    if(input.spark > 0.0f)
    {
        // 白熱した先端から橙色の細い尾へ滑らかに減光する
        float t = input.uv.x * 0.5f + 0.5f;
        // 敵機の赤い光跡は通常の橙色の火花と区別する
        if(input.color.r > 3.0f)
        {
            float glow = exp2(-4.0f * input.uv.y * input.uv.y);
            float profile = smoothstep(0.0f, 0.45f, t) * (1.0f - smoothstep(0.88f, 1.0f, t));
            return float4((input.color.rgb + float3(0, 0.24f, 0.12f) * glow) * glow * profile * input.color.a, 0);
        }
        // 青い光跡は中心を白く、周囲を青く発光させる
        if(input.color.b > input.color.r)
        {
            float glow = exp2(-4.0f * input.uv.y * input.uv.y);
            float profile = smoothstep(0.0f, 0.65f, t) * (1.0f - smoothstep(0.86f, 1.0f, t));
            float3 light = input.color.rgb * glow + pow(glow, 6.0f) * float3(0.8f, 1.6f, 2.0f);
            return float4(light * profile * input.color.a, 0);
        }
        float y = input.uv.y / lerp(0.4f, 1.0f, t);
        float intensity = smoothstep(0.0f, 0.8f, t) * (1.0f - smoothstep(0.82f, 1.0f, t));
        float3 hot = lerp(input.color.rgb * float3(1, 0.45f, 0.2f), float3(1, 0.8f, 0.35f), t * t);
        float opacity = exp2(-5.0f * y * y) * intensity * input.color.a;
        return float4(hot * opacity * 1.6f, opacity * 0.8f);
    }
    float r2 = dot(input.uv, input.uv);
    float glow = saturate(1.0f - r2);
    float core = exp2(-16.0f * r2);
    float3 color = input.color.rgb * glow * glow + core * 0.65f;
    return float4(color * input.color.a, 0.0f);
}
