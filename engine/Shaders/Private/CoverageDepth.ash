// Build a two-level far-depth hierarchy from the CURRENT camera prepass.
// One 8x8 wave group covers one 32x32 tile. A background pixel (D32=1)
// prevents rejection for any tile containing it, including masked apertures.
Texture2D<float> CameraDepth : register(t0);
RWByteAddressBuffer FarDepth : register(u0);
groupshared uint SharedDepth;

[numthreads(8, 8, 1)]
void CSMain(uint3 id : SV_DispatchThreadID, uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    uint width, height;
    CameraDepth.GetDimensions(width, height);
    const uint2 size = uint2(width, height);
    const uint2 grid = (size + 3u) / 4u;
    if (lane == 0u) SharedDepth = 0u;
    GroupMemoryBarrierWithGroupSync();

    if (all(id.xy < grid))
    {
        float depth = 0.0f;
        [unroll] for (uint y = 0; y < 4; ++y)
        {
            [unroll] for (uint x = 0; x < 4; ++x)
            {
                const uint2 p = min(size - 1u, id.xy * 4u + uint2(x, y));
                depth = max(depth, CameraDepth.Load(int3(p, 0)));
            }
        }
        FarDepth.Store(4u * (id.y * grid.x + id.x), asuint(depth));
        InterlockedMax(SharedDepth, asuint(depth));
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane == 0u)
        FarDepth.Store(4u * (grid.x * grid.y + group.y * ((grid.x + 7u) / 8u) + group.x), SharedDepth);
}

