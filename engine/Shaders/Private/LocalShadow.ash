// Faces run +X, -X, +Y, -Y, +Z, -Z in lamp-major order.
// Keep the two-texel guard, near plane and bases in sync with LocalShadowCache.
#ifndef ANT_LOCAL_SHADOW_CUSTOM_MAP
Texture2D<float> LocalShadowDepth : register(t16);
#endif

float LocalVisibility(uint index, float3 lightToReceiver, float range, float3 normal, float sourceRadius, float3 strip = float3(0,0,0))
{
    [branch] if ((LightingOptions.w & 256u) == 0u) return 1.0f;
    uint movingMask = 63u;
#if !defined(ANT_LOCAL_SHADOW_CUSTOM_MAP)
    [branch] if ((LightingOptions.w & 2048u) != 0u)
    {
        if (index >= 128u) return 1.0f;
        const uint component = (index >> 2u) & 3u;
        const uint shift = (index & 3u) * 8u;
        // The CPU packs four byte-sized slots per word. Reinterpret the
        // whole vector before dynamic indexing: SM5 float lane selection
        // can otherwise flush a sparsely populated word to zero.
        const uint physical = (asuint(LocalColorAndIntensity[index >> 4u])[component] >> shift) & 255u;
        if (!physical) return 1.0f;
        movingMask = (asuint(LocalDirectionAndOuterCosine[index >> 4u])[component] >> shift) & 63u;
        index = physical - 1u;
    }
#endif
    if (index >= 64u) return 1.0f;
    const float nearZ = min(.12f, .055f * range);
    const float3 a = abs(lightToReceiver);
    const float d = max(a.x, max(a.y, a.z));
    if (d <= nearZ) return 1.0f;

    const float3 v = lightToReceiver;
    const float3 s = float3(v.x >= 0 ? 1 : -1, v.y >= 0 ? 1 : -1, v.z >= 0 ? 1 : -1);
    uint face;
    float2 uv;
    if (d == a.x)
    {
        face = v.x >= 0 ? 0u : 1u;
        uv = float2(s.x * v.y, v.z);
    }
    else if (d == a.y)
    {
        face = v.y >= 0 ? 2u : 3u;
        uv = float2(-s.y * v.x, v.z);
    }
    else
    {
        face = v.z >= 0 ? 4u : 5u;
        uv = float2(s.z * v.x, v.y);
    }

    uint width, height;
    LocalShadowDepth.GetDimensions(width, height);
    const float tile = width / 24u;
    const float interior = tile - 4.0f;
    const uint id = index * 6u + face;
    const bool hasMoving = (movingMask & (1u << face)) != 0u;
    const float2 center = (float2(id % 24u, id / 24u) + .5f) * tile;
    const float2 texel = center + uv * float2(.5f, -.5f) * (interior / d);
    const float2 invSize = rcp(float2(width, height));
    const float projection = range / (range - nearZ);
    const float bias = .0013f + .05f * d / interior;
    // Perspective depth is affine across a receiver plane. Derive its gradient
    // in cube texels using the same per-face basis as the atlas projection.
    const float2 plane = face < 2u ? float2(s.x*normal.y,-normal.z) :
        (face < 4u ? float2(-s.y*normal.x,-normal.z) : float2(s.z*normal.x,-normal.y));
    const float forward = dot(normal, v) / d;
    const float invForward = (forward < 0 ? -1.0f : 1.0f) / max(abs(forward),.18f);
    const float2 slope = -projection * nearZ / d * (2.0f / interior) * invForward * plane;
    // One bilinear shadow lookup straddles four neighboring texel centers.
    // Compensate for their projected plane slope independently on each tier.
    const float gap = abs(slope.x) + abs(slope.y);
    const float planeDepth = projection * (1 - nearZ / max(nearZ,d-bias));
    const float receiver = planeDepth - .91f * gap;
    const float movingReceiver = planeDepth - 1.82f * gap;
    // Estimate the emitter's projected footprint at the blocker, then subtract
    // its footprint at the receiver. Keep a one-texel guard against adjacent
    // cubemap faces. The sparse pattern is fixed in light space.
    const float radius = sourceRadius > 0.0f ? sourceRadius : SunShadowParameters.z;
    const float2 margin = max(0.0f, tile*.5f-1.01f-abs(texel-center));
    const float reach = min(margin.x,margin.y);
    float widthFilter = 1;
    const float2 movingTile = float2(id % 48u, id / 48u) * (tile * .5f) + float2(0, height * 4u / 5u);
    const float2 movingTexel = movingTile + .5f * (texel-center+tile*.5f);
    [branch] if (radius>0)
    {
        const float projected = radius * interior*.5f;
        const float span = min(reach,clamp(projected / d,1.0f,5.0f));
        float distanceSum=0, count=0;
        [unroll] for(int k=0;k<5;++k)
        {
            const float2 tap = k==4 ? 0.0f : float2((k&1)?1:-1,(k&2)?1:-1)*span*.66f;
            const int2 aTexel = int2(texel+tap);
            const int2 bTexel = int2(movingTexel+tap*.5f);
            // Compare at the actual sampled texel centers. Translate moving
            // strip offsets back into the full-resolution cube's pixel units.
            const float sa = dot(slope, float2(aTexel)+.5f-texel);
            const float sb = dot(slope, (float2(bTexel)+.5f-movingTexel)*2.0f);
            const float staticDepth = LocalShadowDepth.Load(int3(aTexel,0));
            float movingDepth = 1.0f;
            [branch] if (hasMoving) movingDepth = LocalShadowDepth.Load(int3(bTexel,0));
            const float depth = min(staticDepth < 1 ? staticDepth-sa : 1,
                movingDepth < 1 ? movingDepth-sb : 1);
            const float z = nearZ / max(.00001f,1-depth*(1-nearZ/range));
            const float w = saturate((d-z-bias)/max(bias,.004f));
            distanceSum += w*z;
            count += w;
        }
        const float blocker = count>.001f ? distanceSum/count : d;
        const float penumbra = projected * max(0,1/max(blocker,nearZ) - 1/d);
        widthFilter = min(min(reach,5.3f), 1+penumbra*.74f);
    }
    float2 p = float2(.84f,.34f)*widthFilter;
    float2 q = float2(-p.y,p.x);
    [branch] if (dot(strip,strip)>0)
    {
        // Project the segment tangent onto the active cube face. Filter parallel
        // to the emitter, closing to a sub-texel cross at a contact.
        const float3 projectedStrip = strip-v*(dot(strip,v)/max(dot(v,v),1e-7f));
        const float2 direction = face < 2u ? float2(s.x*projectedStrip.y,-projectedStrip.z) :
            (face < 4u ? float2(-s.y*projectedStrip.x,-projectedStrip.z) :
                         float2(s.z*projectedStrip.x,-projectedStrip.y));
        const float2 axis = dot(direction,direction) > 1e-8f ? normalize(direction) : float2(1,0);
        const float penumbra = max(widthFilter-1,0);
        p = axis*min(reach,.55f+1.18f*penumbra);
        q = float2(-axis.y,axis.x)*min(reach,.55f+.37f*penumbra);
    }
    float visibility = .25f * (
        LocalShadowDepth.SampleCmpLevelZero(ShadowSampler, (texel + p) * invSize, receiver + dot(slope,p)) +
        LocalShadowDepth.SampleCmpLevelZero(ShadowSampler, (texel - p) * invSize, receiver - dot(slope,p)) +
        LocalShadowDepth.SampleCmpLevelZero(ShadowSampler, (texel + q) * invSize, receiver + dot(slope,q)) +
        LocalShadowDepth.SampleCmpLevelZero(ShadowSampler, (texel - q) * invSize, receiver - dot(slope,q)));
    float moving = 1.0f;
    [branch] if (hasMoving)
        moving = LocalShadowDepth.SampleCmpLevelZero(ShadowSampler, movingTexel * invSize, movingReceiver);
#if !defined(ANT_LOCAL_SHADOW_CUSTOM_MAP)
    // Skin can be much closer than a texel of the moving depth tier. Filter a
    // full tent on this tier even when the inferred source footprint is small.
    // The slope correction is per tap and respects the half-size moving tile.
    [branch] if (hasMoving && (PrimitiveIds.z & 0x200u) != 0u)
    {
        const float r = min(.73f, max(.0f,.5f*reach-.55f));
        const float2 a = float2(.91f,.4146f)*r;
        const float2 b = float2(-a.y,a.x);
        const float around = .25f*(
            LocalShadowDepth.SampleCmpLevelZero(ShadowSampler,(movingTexel + a)*invSize,movingReceiver+2*dot(slope,a))+
            LocalShadowDepth.SampleCmpLevelZero(ShadowSampler,(movingTexel - a)*invSize,movingReceiver-2*dot(slope,a))+
            LocalShadowDepth.SampleCmpLevelZero(ShadowSampler,(movingTexel + b)*invSize,movingReceiver+2*dot(slope,b))+
            LocalShadowDepth.SampleCmpLevelZero(ShadowSampler,(movingTexel - b)*invSize,movingReceiver-2*dot(slope,b)));
        moving = lerp(moving,around,.74f);
    }
#endif
    [branch] if (widthFilter > 1.15f)
    {
        const float2 inner=widthFilter*float2(.154f,.392f);
        const float2 across=float2(-inner.y,inner.x);
        const float centerVisibility = .25f*(
            LocalShadowDepth.SampleCmpLevelZero(ShadowSampler, (texel + inner) * invSize, receiver + dot(slope,inner))+
            LocalShadowDepth.SampleCmpLevelZero(ShadowSampler, (texel - inner) * invSize, receiver - dot(slope,inner))+
            LocalShadowDepth.SampleCmpLevelZero(ShadowSampler, (texel + across) * invSize, receiver + dot(slope,across))+
            LocalShadowDepth.SampleCmpLevelZero(ShadowSampler, (texel - across) * invSize, receiver - dot(slope,across)));
        float movingWide = 1.0f;
        [branch] if (hasMoving) movingWide = .25f*(
            LocalShadowDepth.SampleCmpLevelZero(ShadowSampler, (movingTexel+inner*.5f)*invSize, movingReceiver + dot(slope,inner))+
            LocalShadowDepth.SampleCmpLevelZero(ShadowSampler, (movingTexel-inner*.5f)*invSize, movingReceiver - dot(slope,inner))+
            LocalShadowDepth.SampleCmpLevelZero(ShadowSampler, (movingTexel+across*.5f)*invSize, movingReceiver + dot(slope,across))+
            LocalShadowDepth.SampleCmpLevelZero(ShadowSampler, (movingTexel-across*.5f)*invSize, movingReceiver - dot(slope,across)));
        const float amount = smoothstep(1.15f,1.94f,widthFilter);
        moving = lerp(moving,movingWide,amount*.72f);
        visibility=lerp(visibility,centerVisibility,amount*.55f);
    }
    return lerp(1.0f, min(visibility,moving), smoothstep(nearZ, nearZ * 1.5f, d));
}
