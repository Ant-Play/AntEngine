float4 VSMain(uint vertex : SV_VertexID) : SV_Position
{
    const float2 uv = float2((vertex << 1) & 2, vertex & 2);
    return float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
}

Texture2D<float4> ReducedImage : register(t4);
ByteAddressBuffer ReadHistogram : register(t6);

float4 PSMain() : SV_Target
{
    const float4 result = ReducedImage.Load(int3(0, 0, 0));
    return float4(result.rgb, ReadHistogram.Load(4) == 5 ? 1.0f : 0.0f);
}
