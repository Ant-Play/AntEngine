cbuffer TonemapConstants : register(b0)
{
    float4 ExposureAndFlags;
};

Texture2D<float4> SceneColor : register(t0);

float4 VSMain(uint vertex : SV_VertexID) : SV_POSITION
{
    const float2 corner = float2((vertex << 1) & 2, vertex & 2);
    return float4(corner * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 PSMain(float4 position : SV_POSITION) : SV_TARGET
{
    const int2 localPixel = int2(position.xy) - int2(ExposureAndFlags.zw);
    const float4 source = SceneColor.Load(int3(localPixel, 0));
    if (ExposureAndFlags.y == 1.0f)
        return source;
    const float3 linearColor = max(source.rgb * exp2(ExposureAndFlags.x), 0.0f);
    const float3 mapped = ExposureAndFlags.y == 2.0f ? saturate(linearColor) :
        linearColor / (1.0f + linearColor);
    const float3 srgb = lerp(mapped * 12.92f,
        1.055f * pow(mapped, 1.0f / 2.4f) - 0.055f, step(0.0031308f, mapped));
    return float4(srgb, source.a);
}
