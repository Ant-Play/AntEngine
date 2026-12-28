cbuffer GeometryView : register(b0)
{
    row_major float4x4 LocalToClip;
    float4 ViewportAndError;
    uint4 ClusterRange;
};

ByteAddressBuffer Clusters : register(t0);
ByteAddressBuffer Candidates : register(t1);
RWByteAddressBuffer DrawArgs : register(u0);
RWByteAddressBuffer Feedback : register(u1);

bool Outside(float4 plane, float3 center, float3 extent)
{
    const float radius = dot(abs(plane.xyz), extent);
    const float rounding = (dot(abs(plane.xyz), abs(center)) + abs(plane.w) + radius) * 1e-6f;
    return dot(plane, float4(center, 1.0f)) < -radius - rounding;
}

void WriteDraw(uint address, uint indexCount, uint firstIndex, uint baseVertex)
{
    DrawArgs.Store4(address, uint4(indexCount, indexCount > 0 ? 1u : 0u, firstIndex, baseVertex));
    DrawArgs.Store(address + 16u, 0u);
}

[numthreads(64, 1, 1)]
void CSMain(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    const uint cluster = dispatchThreadId.x;
    if (cluster >= ClusterRange.y)
        return;
    const uint candidate = ClusterRange.x + cluster;
    const uint address = Candidates.Load(candidate * 4u) * 96u;
    const uint4 lower = Clusters.Load4(address);
    const uint4 upper = Clusters.Load4(address + 16u);
    const float3 center = 0.5f * (asfloat(lower.xyz) + asfloat(upper.xyz));
    const float3 extent = 0.5f * (asfloat(upper.xyz) - asfloat(lower.xyz));
    const float4x4 column = transpose(LocalToClip);
    const float4 px = column[0], py = column[1], pz = column[2], pw = column[3];
    const uint feedbackAddress = candidate * 4u;
    const uint coarseArgs = candidate * 20u;
    const uint detailArgs = (ClusterRange.w + candidate) * 20u;
    if (Outside(pw + px, center, extent) || Outside(pw - px, center, extent) ||
        Outside(pw + py, center, extent) || Outside(pw - py, center, extent) ||
        Outside(pz, center, extent) || Outside(pw - pz, center, extent))
    {
        WriteDraw(coarseArgs, 0, 0, 0);
        WriteDraw(detailArgs, 0, 0, 0);
        Feedback.Store(feedbackAddress, 0u);
        return;
    }

    const float4 hc = mul(float4(center, 1.0f), LocalToClip);
    const float wMin = max(hc.w - dot(abs(pw.xyz), extent), 1e-5f);
    const float xMax = abs(hc.x) + dot(abs(px.xyz), extent);
    const float yMax = abs(hc.y) + dot(abs(py.xyz), extent);
    const float wRate = length(pw.xyz);
    const float xScale = (length(px.xyz) + xMax / wMin * wRate) * 0.5f * ViewportAndError.x / wMin;
    const float yScale = (length(py.xyz) + yMax / wMin * wRate) * 0.5f * ViewportAndError.y / wMin;
    const float screenScale = max(xScale, yScale);
    const uint maxLevel = lower.w - 1u;
    uint desiredLevel = maxLevel;
    [loop] for (uint level = 0; level < maxLevel; ++level)
    {
        const float error = asfloat(Clusters.Load(address + 32u + level * 16u));
        if (error * screenScale <= ViewportAndError.z)
        {
            desiredLevel = level;
            break;
        }
    }

    uint selectedLevel = desiredLevel;
    uint4 lod = Clusters.Load4(address + 32u + selectedLevel * 16u);
    [loop] while (selectedLevel > 0u && lod.z == 0xffffffffu)
    {
        --selectedLevel;
        lod = Clusters.Load4(address + 32u + selectedLevel * 16u);
    }

    if (selectedLevel == 0u)
    {
        WriteDraw(coarseArgs, lod.w, upper.w, 0u);
        WriteDraw(detailArgs, 0, 0, 0);
    }
    else
    {
        WriteDraw(coarseArgs, 0, 0, 0);
        WriteDraw(detailArgs, lod.w, lod.y, lod.z);
    }
    const uint coverage = (uint)min(65535.0f, screenScale * length(extent));
    // A conservative projected deviation bound in sixteenths of a pixel,
    // saturating at 63.9375. Bit 31 is reserved for current-view occlusion.
    const uint bound = (uint)min(1023.0f, ceil(max(0.0f, asfloat(lod.x) * screenScale) * 16.0f));
    Feedback.Store(feedbackAddress, 1u | (desiredLevel << 1u) | (selectedLevel << 3u) |
        (coverage << 5u) | (bound << 21u));
}
