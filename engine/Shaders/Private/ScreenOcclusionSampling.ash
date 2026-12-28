ByteAddressBuffer ScreenOcclusion : register(t9);

float2 ReadScreenVisibility(float2 pixel, float viewZ, out float4 bounce)
{
    bounce = 0.0f;
    const uint stride = ScreenOcclusion.Load(8u);
    const uint2 size = ScreenOcclusion.Load2(0);
    const float2 at = (pixel - 1.0f) * .5f;
    const int2 base = int2(floor(at));
    const float2 fraction = frac(at);
    const float tolerance = max(.012f, abs(viewZ) * .012f);
    float2 sum = 0.0f;
    float total = 0.0f;
    [unroll] for (uint i=0; i<4; ++i)
    {
        const int2 corner = int2(i & 1u, i >> 1u);
        const uint2 q = uint2(clamp(base + corner, 0, int2(size) - 1));
        const uint address = 16u + (q.y * size.x + q.x) * stride;
        const uint2 words = ScreenOcclusion.Load2(address);
        const float z = asfloat(words.x);
        const float dz = (z - viewZ) / tolerance;
        const float2 w = lerp(1.0f - fraction, fraction, float2(corner));
        const float weight = z != 0.0f ? w.x*w.y * saturate(1.0f - .0625f*dz*dz) / (1.0f+dz*dz) : 0.0f;
        sum += weight * float2(words.y & 65535u, words.y >> 16u) / 65535.0f;
        [branch] if (stride == 12u)
        {
            const uint code = ScreenOcclusion.Load(address+8u);
            const float4 rgbw = float4(uint4(code,code>>8u,code>>16u,code>>24u)&255u)/255.0f;
            bounce += weight * rgbw * rgbw;
        }
        total += weight;
    }
    bounce /= max(.35f,total);
    return total > 1e-5f ? sum / total : 1.0f;
}
