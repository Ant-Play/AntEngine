Texture2D<float4> SourceMip : register(t1);
RWTexture2D<float4> DestinationMip : register(u3);

[numthreads(8, 8, 1)]
void CSMain(uint2 pixel : SV_DispatchThreadID)
{
    uint width, height;
    DestinationMip.GetDimensions(width, height);
    if (pixel.x >= width || pixel.y >= height)
        return;
    int2 p = int2(pixel * 2);
    DestinationMip[pixel] = 0.25f * (SourceMip.Load(int3(p, 0)) +
        SourceMip.Load(int3(p + int2(1, 0), 0)) + SourceMip.Load(int3(p + int2(0, 1), 0)) +
        SourceMip.Load(int3(p + int2(1, 1), 0)));
}
