#include "Lighting.hlsli"
#include "ModelVertex.hlsli"

// 格子までの距離を画素単位で求め、遠方で密集する線を徐々に消す
float gridLine(float2 uv, float halfWidth)
{
    float2 footprint = max(fwidth(uv), 0.000001f);
    float2 distance = abs(frac(uv + 0.5f) - 0.5f) / footprint;
    float2 coverage = saturate(halfWidth + 0.5f - distance);
    coverage *= 1.0f - smoothstep(0.15f, 0.5f, footprint);
    return max(coverage.x, coverage.y);
}

SurfaceOutput PS_Main(PS_INPUT input)
{
    float3 normal = input.normal;
    float3 albedo;
    float marker = 0.0f;
    if(input.uv.x < 0.0f)
    {
        // Y方向の倍率がゼロでも床の法線を保つため、面上の二方向から求める
        normal = cross(ddx(input.worldPosition), ddy(input.worldPosition));

        // 床を拡大しても一目盛りはワールド座標の 1 単位に保つ
        float2 grid = input.worldPosition.xz;
        float edge = max(gridLine(grid, 0.65f), gridLine(grid / 5.0f, 1.35f));
        albedo = lerp(1.0f, 0.008f, edge);

        // X軸は赤、Z軸は青で描き、画面上の線幅を一定に保つ
        float2 axis = saturate(3.0f - abs(grid) / max(fwidth(grid), 0.000001f));
        albedo = lerp(albedo, float3(1.0f, 0.035f, 0.02f), axis.y);
        albedo = lerp(albedo, float3(0.02f, 0.18f, 1.0f), axis.x);

        // 原点を中心に黒縁の黄色いリングを描く
        float radius = length(grid);
        float ring = abs(radius - 0.3f) / max(fwidth(radius), 0.000001f);
        albedo *= saturate(ring - 3.0f);
        marker = saturate(2.0f - ring);
    }
    else
    {
        albedo = lerp(1.0f, 0.008f, gridLine(input.uv, 0.875f));
    }
    if(baseColor.w > 0 && input.uv.x >= 0)
    {
        albedo = 1;
        marker = 0;
    }
    SurfaceOutput output = shadeSurface(albedo, input.worldPosition, normalize(normal), input.position.xy);
    // 影の中でも原点を見失わないよう、照明計算後にリングを重ねる
    float fog = max(length(input.worldPosition - gEye) - gFogStart, 0.0f) * gFogDensity;
    output.color.rgb = lerp(output.color.rgb, float3(1.0f, 0.72f, 0.01f), marker * exp(-fog * fog));
    return output;
}
