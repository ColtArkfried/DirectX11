TextureCube<float4> sky : register(t0);
SamplerState skySampler : register(s0);
RWTexture2DArray<float4> filtered : register(u0);

// Direct3D の面順とテクセル中心からワールド方向を求める
float3 cubeDirection(uint face, float2 uv)
{
    float x = uv.x;
    float y = -uv.y;
    if(face == 0) return float3(1, y, -x);
    if(face == 1) return float3(-1, y, x);
    if(face == 2) return float3(x, 1, -y);
    if(face == 3) return float3(x, -1, y);
    if(face == 4) return float3(x, y, 1);
    return float3(-x, y, -1);
}

[numthreads(8, 8, 1)]
void Prefilter(uint3 id : SV_DispatchThreadID)
{
    uint width, height, layers;
    filtered.GetDimensions(width, height, layers);
    if(id.x >= width || id.y >= height) return;
    float3 n = normalize(cubeDirection(id.z, (id.xy + 0.5f) * (2.0f / width) - 1));
    // 鏡面用は256から16までの5段階。拡散用は各面が8×8の独立したキューブ
    if(width == 256)
    {
        filtered[id] = sky.SampleLevel(skySampler, n, 0);
        return;
    }
    bool diffuse = width == 8;
    float roughness = log2(256.0f / width) / 4.0f;
    float alpha = roughness * roughness;
    float3 t = normalize(cross(abs(n.y) < 0.99f ? float3(0,1,0) : float3(1,0,0), n));
    float3 b = cross(n, t);
    float3 sum = 0;
    float weight = 0;
    // Hammersley 列で拡散は余弦分布、鏡面は GGX の半角ベクトルを重点サンプリング
    for(uint i = 0; i < 256; ++i)
    {
        float phi = 6.2831853f * i / 256;
        float u = reversebits(i) * 2.3283064365386963e-10f;
        float z = sqrt((1 - u) / (diffuse ? 1 : 1 + (alpha * alpha - 1) * u));
        float3 h = n * z + (t * cos(phi) + b * sin(phi)) * sqrt(saturate(1 - z * z));
        float3 l = diffuse ? h : reflect(-n, h);
        float w = diffuse ? 1 : saturate(dot(n, l));
        sum += sky.SampleLevel(skySampler, l, 0).rgb * w;
        weight += w;
    }
    filtered[id] = float4(sum / weight, 1);
}
