float4 VSMain(uint vertex : SV_VertexID) : SV_Position
{
    const float2 uv = float2((vertex << 1) & 2, vertex & 2);
    return float4(uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
}

Texture2D<float4> Channel : register(t0);

float4 PSMain() : SV_Target
{
    return Channel.Load(int3(0, 0, 0));
}
