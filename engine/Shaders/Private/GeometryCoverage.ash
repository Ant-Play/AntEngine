// The camera already wrote exact opaque depth for this selected cut. Only
// drop an indirect draw if every tile under ALL eight corners of the static
// cluster's projected bounds is strictly nearer. No previous-frame visibility.
cbuffer GeometryView : register(b0)
{
    row_major float4x4 LocalToClip;
    float4 ViewportAndError;
    uint4 ClusterRange;
};

ByteAddressBuffer Clusters : register(t0);
ByteAddressBuffer Candidates : register(t1);
ByteAddressBuffer FarDepth : register(t2);
RWByteAddressBuffer DrawArgs : register(u0);
RWByteAddressBuffer Feedback : register(u1);

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= ClusterRange.y) return;
    const uint index = ClusterRange.x + id.x;
    const uint feedback = Feedback.Load(index * 4u);
    if ((feedback & 1u) == 0u) return;
    const uint address = Candidates.Load(index * 4u) * 96u;
    const float3 a = asfloat(Clusters.Load3(address));
    const float3 b = asfloat(Clusters.Load3(address + 16u));
    float3 lo = 1.0f, hi = -1.0f;
    [unroll] for (uint i = 0; i < 8u; ++i)
    {
        const float3 q = float3((i & 1u) ? b.x : a.x, (i & 2u) ? b.y : a.y, (i & 4u) ? b.z : a.z);
        const float4 h = mul(float4(q, 1.0f), LocalToClip);
        if (h.w <= 1e-4f || h.z <= 0.0f) return;
        float3 ndc = h.xyz / h.w;
        ndc.y = -ndc.y;
        lo = min(lo, ndc);
        hi = max(hi, ndc);
    }
    const uint2 size = (uint2)ViewportAndError.xy;
    const uint2 lower = (uint2)clamp((lo.xy * 0.5f + 0.5f) * size - 2.0f, 0.0f, size - 1u);
    const uint2 upper = (uint2)clamp((hi.xy * 0.5f + 0.5f) * size + 2.0f, 0.0f, size - 1u);
    const uint2 grid = (size + 3u) / 4u;
    const bool wide = any(upper / 4u - lower / 4u >= 4u);
    const uint w = wide ? 32u : 4u;
    const uint stride = wide ? (grid.x + 7u) / 8u : grid.x;
    const uint base = wide ? grid.x * grid.y : 0u;
    const uint2 first = lower / w;
    const uint2 last = upper / w;
    if (any(last - first >= 6u)) return;

    [loop] for (uint y = first.y; y <= last.y; ++y)
    {
        [loop] for (uint x = first.x; x <= last.x; ++x)
        {
            const float farthest = asfloat(FarDepth.Load(4u * (base + stride * y + x)));
            if (!(farthest + 0.000004f < lo.z)) return;
        }
    }
    // IndexCountPerInstance and InstanceCount are adjacent. Don't alter shadow
    // slots or the original choice encoded in the remaining feedback bits.
    DrawArgs.Store2(20u * index, uint2(0,0));
    DrawArgs.Store2(20u * (ClusterRange.w + index), uint2(0,0));
    Feedback.Store(4u * index, feedback | 0x80000000u);
}

