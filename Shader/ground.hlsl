// ===================================================================
// 定数バッファ (C++から送られてくるWVP行列)
// ===================================================================
cbuffer ConstantBuffer : register(b0)
{
    matrix world;
    matrix view;
    matrix projection;
    matrix light;
};


// テクスチャとサンプラー
Texture2D gTexture : register(t0);
SamplerState gSampler : register(s0);

// 頂点シェーダー入力構造体
struct VS_INPUT
{
    float3 position : POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};

// 頂点シェーダー出力 / ピクセルシェーダー入力構造体
struct PS_INPUT
{
    float4 position : SV_POSITION;
    float3 normal : NORMAL;
    float2 uv : TEXCOORD0;
};

// ===================================================================
// 頂点シェーダー (VS_Main)
// ===================================================================
PS_INPUT VS_Main(VS_INPUT input)
{
    PS_INPUT output;

    // 頂点位置の変換 (Local -> World -> View -> Projection)
    float4 worldPos = mul(float4(input.position, 1.0f), world);
    float4 viewPos = mul(worldPos, view);
    output.position = mul(viewPos, projection);

    // 法線の変換（簡易ライト・拡散光計算用）
    output.normal = mul(input.normal, (float3x3) world);
    output.uv = input.uv;

    return output;
}

// ===================================================================
// ピクセルシェーダー (PS_Main) 
// ===================================================================
float4 PS_Main(PS_INPUT input) : SV_TARGET
{
    float4 texColor = gTexture.Sample(gSampler, input.uv);
    
    // 簡易ディフューズライティング
    float3 lightDir = normalize(float3(0.5f, 1.0f, -0.5f));
    float3 N = normalize(input.normal);
    float diffuse = max(dot(N, lightDir), 0.3f);

    return float4(texColor.rgb * diffuse, texColor.a);
}
