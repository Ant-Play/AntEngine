// Coordinates and kernel distances are in the directional light's XY plane.
// The map stores conventional orthographic depth increasing away from the sun.
static const float SunShadowMaxBlockerDistance = 32.0f;
static const float SunShadowGuard = 2.0f;

struct SunShadowLookup
{
    float3 FinePosition;
    float3 CoarsePosition;
    float3 FineScale;
    float3 CoarseScale;
    float2 FineInverseExtent;
    float2 CoarseInverseExtent;
    float2 ReceiverSlope;
    float FineBias;
    float CoarseBias;
    float FineWeight;
    float TilePixels;
    float InteriorPixels;
    uint CenterEntry;
    bool HasCoarse;
};

float3 ShadowMatrixAxis(row_major float4x4 projection, uint axis)
{
    return float3(projection[0][axis], projection[1][axis], projection[2][axis]);
}

float2 SunReceiverSlope(row_major float4x4 projection, float3 geometricNormal)
{
    const float3 lightX = normalize(ShadowMatrixAxis(projection, 0u));
    const float3 lightY = normalize(ShadowMatrixAxis(projection, 1u));
    const float3 lightZ = normalize(ShadowMatrixAxis(projection, 2u));
    const float z = dot(geometricNormal, lightZ);
    const float denominator = (z < 0.0f ? -1.0f : 1.0f) * max(abs(z), 0.2f);
    return -float2(dot(geometricNormal, lightX), dot(geometricNormal, lightY)) / denominator;
}

float MapFineSunTap(SunShadowLookup lookup, float2 worldOffset, out float2 pixel)
{
    pixel = 0.0f;
    if (lookup.FineWeight <= 0.0f)
        return 0.0f;

    const float2 position = lookup.FinePosition.xy + worldOffset * lookup.FineScale.xy;
    const int2 page = int2(floor(position));
    const int2 center = int2(lookup.FinePosition.xy);
    uint entry = all(page == center) ? lookup.CenterEntry : LoadVirtualShadowPage(page);
    float2 localPosition = position - float2(page);
    float weight = VirtualShadowPageWeight(entry);
    if (weight <= 0.0f && !lookup.HasCoarse)
    {
        // Fully resident views can omit the coarse map. A disk tap can still
        // use the receiver page's guard, even if the tap has no requested page.
        localPosition = position - float2(center);
        const float2 overhang = max(-localPosition, localPosition - 1.0f) * lookup.InteriorPixels;
        const float outside = max(overhang.x, overhang.y);
        weight = saturate(SunShadowGuard - 0.5f - outside);
        entry = lookup.CenterEntry;
    }
    else if (weight > 0.0f && lookup.HasCoarse && (entry & 0x10000u) == 0u)
    {
        weight = BlendVirtualShadowPageWeight(page, localPosition, weight, false);
    }
    if (weight <= 0.0f)
        return 0.0f;

    const uint2 slot = VirtualShadowTile(entry);
    pixel = float2(slot) * lookup.TilePixels + SunShadowGuard +
        float2(localPosition.x, 1.0f - localPosition.y) * lookup.InteriorPixels;
    return min(weight, lookup.FineWeight);
}

float2 MapCoarseSunTap(SunShadowLookup lookup, float2 worldOffset)
{
    return lookup.CoarsePosition.xy + worldOffset * lookup.CoarseScale.xy * float2(1.0f, -1.0f);
}

void AddSunBlocker(float depth, float receiverDepth, float inverseDepthRange, float bias,
    float2 worldOffset, float2 receiverSlope, float sampleWeight, inout float2 blockers)
{
    const float depthGap = (receiverDepth - depth) / inverseDepthRange;
    const float distanceInFrontOfPlane = depthGap + min(0.0f, dot(worldOffset, receiverSlope));
    const float biasMeters = bias / inverseDepthRange;
    const float weight = sampleWeight * saturate((distanceInFrontOfPlane - biasMeters) / max(0.001f, 0.5f * biasMeters));
    blockers += weight * float2(1.0f, clamp(depthGap, 0.0f, SunShadowMaxBlockerDistance));
}

void FindSunBlocker(SunShadowLookup lookup, float2 worldOffset, inout float2 blockers)
{
    float2 pixel;
    const float fineWeight = MapFineSunTap(lookup, worldOffset, pixel);
    if (fineWeight > 0.0f)
    {
        const int2 texel = int2(pixel);
        const float depth = VirtualShadowDepth.Load(int3(texel, 0));
        const float2 texelOffset = (float2(texel) + 0.5f - pixel) * float2(1.0f, -1.0f) /
            (lookup.FineScale.xy * lookup.InteriorPixels);
        AddSunBlocker(depth, lookup.FinePosition.z, lookup.FineScale.z, lookup.FineBias,
            worldOffset + texelOffset, lookup.ReceiverSlope, fineWeight, blockers);
    }
    if (fineWeight < 1.0f && lookup.HasCoarse)
    {
        const float2 uv = MapCoarseSunTap(lookup, worldOffset);
        if (all(uv >= 0.0f) && all(uv < 1.0f))
        {
            const float2 coarsePixel = uv / lookup.CoarseInverseExtent;
            const int2 texel = int2(coarsePixel);
            const float depth = ShadowMap.Load(int3(texel, 0));
            const float2 texelOffset = (float2(texel) + 0.5f - coarsePixel) * float2(1.0f, -1.0f) *
                lookup.CoarseInverseExtent / lookup.CoarseScale.xy;
            AddSunBlocker(depth, lookup.CoarsePosition.z, lookup.CoarseScale.z, lookup.CoarseBias,
                worldOffset + texelOffset, lookup.ReceiverSlope, 1.0f - fineWeight, blockers);
        }
    }
}

float FilterSunTap(SunShadowLookup lookup, float2 worldOffset, float fallbackVisibility)
{
    float2 pixel;
    const float fineWeight = MapFineSunTap(lookup, worldOffset, pixel);
    const float planeOffset = min(0.0f, dot(worldOffset, lookup.ReceiverSlope));
    float visibility = fallbackVisibility;
    if (fineWeight < 1.0f && lookup.HasCoarse)
    {
        const float2 uv = MapCoarseSunTap(lookup, worldOffset);
        if (all(uv >= 0.0f) && all(uv <= 1.0f))
            visibility = ShadowMap.SampleCmpLevelZero(ShadowSampler, uv,
                lookup.CoarsePosition.z - lookup.CoarseBias + planeOffset * lookup.CoarseScale.z);
    }
    if (fineWeight > 0.0f)
    {
        const float fine = VirtualShadowDepth.SampleCmpLevelZero(ShadowSampler, pixel * lookup.FineInverseExtent,
            lookup.FinePosition.z - lookup.FineBias + planeOffset * lookup.FineScale.z);
        visibility = lerp(visibility, fine, fineWeight);
    }
    return visibility;
}

float SampleSoftSunShadow(float3 biasedPosition, float3 geometricNormal, float coarseBias, bool hasCoarse,
    float3 finePosition, float fineBias, float fineWeight, uint fineEntry, float2 fineInverseExtent,
    float hardVisibility)
{
    SunShadowLookup lookup = (SunShadowLookup)0;
    lookup.FineWeight = fineWeight;
    lookup.FinePosition = finePosition;
    lookup.CenterEntry = fineEntry;
    lookup.FineBias = fineBias;
    lookup.FineInverseExtent = fineInverseExtent;
    lookup.CoarseBias = coarseBias;
    lookup.HasCoarse = hasCoarse;

    if (fineWeight > 0.0f)
    {
        lookup.TilePixels = float(VirtualShadowInfo.w & 0xffffu);
        lookup.InteriorPixels = lookup.TilePixels - 2.0f * SunShadowGuard;
        lookup.FineScale = float3(length(ShadowMatrixAxis(WorldToVirtualShadow, 0u)),
            length(ShadowMatrixAxis(WorldToVirtualShadow, 1u)), length(ShadowMatrixAxis(WorldToVirtualShadow, 2u)));
        lookup.ReceiverSlope = SunReceiverSlope(WorldToVirtualShadow, geometricNormal);
    }
    if (lookup.HasCoarse)
    {
        uint width, height;
        ShadowMap.GetDimensions(width, height);
        const float4 clip = mul(float4(biasedPosition, 1.0f), WorldToShadowClip);
        lookup.CoarsePosition = clip.xyz / max(clip.w, 1e-6f);
        lookup.CoarsePosition.xy = lookup.CoarsePosition.xy * float2(0.5f, -0.5f) + 0.5f;
        lookup.HasCoarse = clip.w > 0.0f && all(lookup.CoarsePosition >= 0.0f) && all(lookup.CoarsePosition <= 1.0f);
        lookup.CoarseInverseExtent = rcp(float2(width, height));
        lookup.CoarseScale = float3(0.5f * length(ShadowMatrixAxis(WorldToShadowClip, 0u)),
            0.5f * length(ShadowMatrixAxis(WorldToShadowClip, 1u)), length(ShadowMatrixAxis(WorldToShadowClip, 2u)));
        if (fineWeight <= 0.0f)
            lookup.ReceiverSlope = SunReceiverSlope(WorldToShadowClip, geometricNormal);
    }
    if (fineWeight <= 0.0f && !lookup.HasCoarse)
        return hardVisibility;

    const float2 texelMeters = fineWeight > 0.0f ? rcp(lookup.FineScale.xy * lookup.InteriorPixels) :
        lookup.CoarseInverseExtent / lookup.CoarseScale.xy;
    const float texelSize = min(texelMeters.x, texelMeters.y);
    const float searchRadius = SunShadowParameters.x * SunShadowMaxBlockerDistance;
    if (searchRadius < 0.5f * texelSize)
        return hardVisibility;

    // Look at the receiver's ray first. Two rings detect adjacent blockers
    // on either side of a hard edge using a fixed light-space sample pattern.
    static const float2 searchOffsets[8] = {
        float2(0.24f, 0.0f), float2(-0.24f, 0.0f), float2(0.0f, 0.24f), float2(0.0f, -0.24f),
        float2(0.64f, 0.64f), float2(-0.64f, 0.64f), float2(0.64f, -0.64f), float2(-0.64f, -0.64f)
    };
    float2 blockers = 0.0f;
    const float2 local = frac(lookup.FinePosition.xy);
    const float2 margin = min(local, 1.0f - local);
    const bool full = (fineEntry & 0x10000u) != 0u;
    // For an entirely resident 3x3 neighbourhood the outer 1/8-page band
    // is the first address at which a missing page could affect blending.
    const float transition = full ? -.875f : .125f;
    const float2 coarseBorder = min(lookup.CoarsePosition.xy, 1.0f - lookup.CoarsePosition.xy);
    // In a complete neighbourhood all nine blockers have unit weight.
    // Keep the texel-centre correction on the physical page of each sample.
    [branch] if (fineWeight >= 1.0f &&
                 all(margin > transition + .6401f * searchRadius * lookup.FineScale.xy))
    {
        const uint2 originPage = uint2(finePosition.xy);
        const float2 texelScale = float2(1,-1) / (lookup.FineScale.xy * lookup.InteriorPixels);
        [unroll] for (uint t=0; t<9; ++t)
        {
            const float2 offset = t == 0 ? 0.0f : searchOffsets[max(t,1u)-1u] * searchRadius;
            const float2 fp = lookup.FinePosition.xy + offset * lookup.FineScale.xy;
            const uint2 page = uint2(fp);
            uint entry = fineEntry;
            [branch] if (any(page != originPage))
                entry = VirtualShadowPages.Load((page.y * VirtualShadowInfo.x + page.x) * 4u);
            const float2 base = float2(VirtualShadowTile(entry)) * lookup.TilePixels + SunShadowGuard;
            const float2 pos = frac(fp);
            const float2 uv = base + float2(pos.x, 1-pos.y) * lookup.InteriorPixels;
            const int2 pixel = int2(uv);
            const float z = VirtualShadowDepth.Load(int3(pixel,0));
            const float2 plane = offset + (float2(pixel) + .5f - uv) * texelScale;
            AddSunBlocker(z, finePosition.z, lookup.FineScale.z, fineBias, plane, lookup.ReceiverSlope, 1.0f, blockers);
        }
    }
    else [branch] if (fineWeight <= 0 && all(coarseBorder > .6401f * searchRadius * lookup.CoarseScale.xy))
    {
        const float2 texelScale = float2(1,-1) * lookup.CoarseInverseExtent / lookup.CoarseScale.xy;
        [unroll] for (uint t=0; t<9; ++t)
        {
            const float2 offset = t == 0 ? 0.0f : searchOffsets[max(t,1u)-1u] * searchRadius;
            const float2 uv = MapCoarseSunTap(lookup,offset) / lookup.CoarseInverseExtent;
            const int2 pixel = int2(uv);
            const float z = ShadowMap.Load(int3(pixel,0));
            const float2 plane = offset + (float2(pixel) + .5f - uv) * texelScale;
            AddSunBlocker(z,lookup.CoarsePosition.z,lookup.CoarseScale.z,coarseBias,plane,lookup.ReceiverSlope,1.0f,blockers);
        }
    }
    else
    {
        FindSunBlocker(lookup, 0.0f, blockers);
        [loop] for (uint i = 0u; i < 8u; ++i)
            FindSunBlocker(lookup, searchOffsets[i] * searchRadius, blockers);
    }
    if (blockers.x <= 0.0f)
        return hardVisibility;

    // In an orthographic light view the source disk sweeps out a circle whose
    // radius is tan(source half-angle) times the receiver-to-blocker distance.
    const float radius = SunShadowParameters.x * (blockers.y / blockers.x);
    const float softWeight = smoothstep(0.5f, 1.5f, radius / texelSize);
    if (softWeight <= 0.0f)
        return hardVisibility;

    static const float2 diskOffsets[12] = {
        float2(0.4082f, 0.0f), float2(-0.4082f, 0.0f), float2(0.0f, 0.4082f), float2(0.0f, -0.4082f),
        float2(0.7543f, 0.3125f), float2(-0.7543f, 0.3125f), float2(0.7543f, -0.3125f), float2(-0.7543f, -0.3125f),
        float2(0.3125f, 0.7543f), float2(-0.3125f, 0.7543f), float2(0.3125f, -0.7543f), float2(-0.3125f, -0.7543f)
    };
    float visibility = 0.0f;
    // All twelve taps can share one atlas address when the entire disk is
    // inside a fully resident tile, including its 1/8-page transition band.
    [branch] if (fineWeight >= 1.0f && all(margin > (full ? 0.f : .125f) + .7544f * radius * lookup.FineScale.xy))
    {
        const uint2 tile = VirtualShadowTile(lookup.CenterEntry);
        const float2 center = float2(tile) * lookup.TilePixels + SunShadowGuard +
            float2(local.x, 1.0f - local.y) * lookup.InteriorPixels;
        const float2 scale = lookup.FineScale.xy * float2(1,-1) * lookup.InteriorPixels;
        [unroll] for (uint tap = 0; tap < 12u; ++tap)
        {
            const float2 offset = radius * diskOffsets[tap];
            const float depth = finePosition.z - fineBias + lookup.FineScale.z * min(0.0f, dot(offset, lookup.ReceiverSlope));
            visibility += VirtualShadowDepth.SampleCmpLevelZero(ShadowSampler,
                (center + scale * offset) * fineInverseExtent, depth);
        }
    }
    else [branch] if (fineWeight <= 0 && all(coarseBorder > .7544f * radius * lookup.CoarseScale.xy))
    {
        [unroll] for (uint tap = 0u; tap < 12u; ++tap)
        {
            const float2 offset = radius * diskOffsets[tap];
            const float depth = lookup.CoarsePosition.z - coarseBias +
                lookup.CoarseScale.z * min(0.0f, dot(offset, lookup.ReceiverSlope));
            visibility += ShadowMap.SampleCmpLevelZero(ShadowSampler, MapCoarseSunTap(lookup,offset),depth);
        }
    }
    else
    {
        [loop] for (uint tap = 0u; tap < 12u; ++tap)
            visibility += FilterSunTap(lookup, diskOffsets[tap] * radius, hardVisibility);
    }
    float average = visibility / 12.0f;
    // Wide edges expose the regular spacing of the first disk, particularly
    // on grazing road surfaces. Refine only the partial coverage band, with
    // six antipodal pairs stratified by area. No per-frame noise or rotation.
    const float fractional = saturate(4.0f * average * (1.0f-average));
    const float detail = smoothstep(1.25f,3.5f,radius/texelSize) * smoothstep(0,.44f,fractional);
    [branch] if (detail>0)
    {
        static const float2 additional[6] = {
            float2(.2014f,.2068f), float2(-.4868f,.1141f), float2(.3561f,-.5384f),
            float2(.1191f,.7544f), float2(-.6826f,-.5329f), float2(.9552f,-.0661f)
        };
        float refined = 0;
        [loop] for(uint pair=0;pair<6;++pair)
        {
            const float2 delta = additional[pair] * radius;
            refined += FilterSunTap(lookup, delta, hardVisibility);
            refined += FilterSunTap(lookup,-delta, hardVisibility);
        }
        average = lerp(average,refined/12.0f,.5f*detail);
    }
    return lerp(hardVisibility, average, softWeight);
}
