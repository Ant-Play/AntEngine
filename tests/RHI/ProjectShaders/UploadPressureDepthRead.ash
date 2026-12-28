float4 VSMain(uint vertex : SV_VertexID) : SV_Position
{
    float2 corner = float2((vertex << 1) & 2, vertex & 2);
    return float4(corner * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
}

Texture2D<float> DepthAtlas : register(t0);

float4 PSMain(float4 pixel : SV_Position) : SV_Target
{
    // Hit geometry in the first and last tiles, then a cleared pixel in the first tile.
    int2 sample = pixel.x < 21.0 ? int2(4, 8) : pixel.x < 43.0 ? int2(180, 120) : int2(12, 8);
    float depth = DepthAtlas.Load(int3(sample, 0));
    return float4(depth, depth, depth, 1.0);
}
