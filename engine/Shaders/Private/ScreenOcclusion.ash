#ifndef ANT_SCREEN_DIFFUSE
#define ANT_SCREEN_DIFFUSE 0
#endif
cbuffer ScreenOcclusionView : register(b0)
{
    row_major float4x4 OcclusionProjection;
    row_major float4x4 OcclusionInvProjection;
    float4 OcclusionControls; // Ambient radius in metres, strength, contact ray length, diffuse coverage.
    float4 SunDirectionView;
#if ANT_SCREEN_DIFFUSE
    row_major float4x4 OcclusionToPrevious;
    float4 BouncePixelOffset;
#endif
};
Texture2D<float> CameraDepth : register(t0);
#if ANT_SCREEN_DIFFUSE
Texture2D<float4> BounceRadiance : register(t1);

// Send the current hit, rather than the receiver, through the old camera.
// History alpha is previous view Z. At a disocclusion the probe result wins.
float4 ReadBounce(int2 pixel, float2 size, float depth, float z)
{
    const float2 uv = (float2(pixel) + .5f - BouncePixelOffset.xy) / size;
    const float4 projected = mul(float4(uv * float2(2,-2) + float2(-1,1), depth,1),OcclusionToPrevious);
    if (projected.w <= .001f) return 0;
    const float2 at = projected.xy / projected.w * float2(.5f,-.5f) + .5f;
    const float2 edge = min(at,1-at);
    if (any(edge <= 0)) return 0;
    const float4 sampleValue = BounceRadiance.Load(int3(int2(at*size),0));
    const float expected = projected.w*z;
    const float gate = (.013f + .009f*expected);
    const float confidence = (1-smoothstep(gate,gate*2.5f,abs(sampleValue.a-expected))) *
        smoothstep(0,.065f,min(edge.x,edge.y)) * float(sampleValue.a>0);
    // An isolated specular highlight is a poor estimate of diffuse emission.
    const float peak = max(sampleValue.r,max(sampleValue.g,sampleValue.b));
    return float4(max(0,sampleValue.rgb)/(1+.52f*peak),1) * confidence;
}
#endif
RWByteAddressBuffer OcclusionOutput : register(u0);

// Reconstruct the actual view position. The same projection also supports asymmetric
// frusta and orthographic editor views, without assuming a particular near/far ratio.
float3 PositionAt(int2 pixel, float depth, float2 size)
{
    const float2 ndc = (float2(pixel) + 0.5f) / size * float2(2, -2) + float2(-1, 1);
    const float4 h = mul(float4(ndc, depth, 1.0f), OcclusionInvProjection);
    return h.xyz / h.w;
}

float3 Neighbor(int2 pixel, int2 size, float3 fallback)
{
    pixel = clamp(pixel, 0, size - 1);
    const float d = CameraDepth.Load(int3(pixel, 0));
    return d < 1.0f ? PositionAt(pixel, d, size) : fallback;
}

float3 SurfaceNormal(int2 pixel, int2 size, float3 p)
{
    const float3 left = p - Neighbor(pixel - int2(1,0), size, p + float3(0,0,1e4f));
    const float3 right = Neighbor(pixel + int2(1,0), size, p + float3(0,0,1e4f)) - p;
    const float3 up = p - Neighbor(pixel - int2(0,1), size, p + float3(0,0,1e4f));
    const float3 down = Neighbor(pixel + int2(0,1), size, p + float3(0,0,1e4f)) - p;
    const float3 n = cross(abs(right.z) < abs(left.z) ? right : left, abs(down.z) < abs(up.z) ? down : up);
    return dot(n,n) > 1e-16f ? normalize(n) : float3(0,0,-1);
}

float AmbientVisibility(int2 center, int2 size, float3 p, float3 n, float clipW, out float4 bounce)
{
    bounce = 0;
    const float radius = OcclusionControls.x;
#if !ANT_SCREEN_DIFFUSE
    if (radius <= 0.0f) return 1.0f;
#endif
    const float search = radius > 0 ? radius : .58f;
    const float2 scale = float2(abs(OcclusionProjection[0][0]), abs(OcclusionProjection[1][1])) *
        float2(size) * (0.5f * search / clipW);
    const float2 radiusPixels = min(scale, 160.0f);
    const float nearBias = 0.045f;
    float obscured = 0.0f;
    // Eight fixed azimuths integrate the upper horizon seen from this receiver. The
    // hemisphere integral of cos(theta) below an elevation h is proportional to sin(h)^2.
    static const float2 axes[4] = {float2(1,0),float2(.70710678f,.70710678f),
        float2(0,1),float2(-.70710678f,.70710678f)};
    [unroll] for (uint a = 0; a < 4; ++a)
    {
        [unroll] for (uint side = 0; side < 2; ++side)
        {
            const float2 ray = axes[a] * (side ? -radiusPixels : radiusPixels);
            float horizon = 0.0f;
            // The first quadratic tap can sit ten pixels away. Probe the first
            // few pixels separately, so the foot of a chair or saucer contact
            // isn't lost as the camera gets closer. Ignore subpixel separation
            // and distant silhouettes. This tap only affects local occlusion.
            const float2 stepUV = ray * min(.0625f, 2.5f / max(1.0f, max(abs(ray.x), abs(ray.y))));
            const int2 nearPixel = center + int2(round(stepUV));
            if (radius > 0 && any(nearPixel != center) && any(abs(ray) > 48.0f) &&
                all(nearPixel >= 0) && all(nearPixel < size))
            {
                const float d = CameraDepth.Load(int3(nearPixel,0));
                if (d < 1.0f)
                {
                    const float3 offset = PositionAt(nearPixel,d,size) - p;
                    const float dist2 = dot(offset,offset);
                    const float height = dot(offset,n) - .00055f;
                    const float h = saturate((height * rsqrt(max(dist2, 1e-10f)) - .075f) / .925f);
                    const float visibility = 1.0f - smoothstep(.0009f,.0144f,dist2);
                    horizon = .87f * h * h * visibility * smoothstep(48.0f,88.0f,max(abs(ray.x),abs(ray.y)));
                }
            }
#if ANT_SCREEN_DIFFUSE
            float support = 0, hitDepth = 0, hitZ = 0;
            int2 hit = center;
            [loop] for (uint j = 1; j <= 6; ++j)
#else
            [unroll] for (uint j = 1; j <= 4; ++j)
#endif
            {
                const int2 samplePixel = center + int2(round(ray * (float(j * j) / 16.0f)));
                if (any(samplePixel < 0) || any(samplePixel >= size)) continue;
                const float d = CameraDepth.Load(int3(samplePixel, 0));
                if (d >= 1.0f) continue;
                const float3 delta = PositionAt(samplePixel, d, size) - p;
                const float distance2 = dot(delta, delta);
                const float elevation = saturate((dot(delta, n) * rsqrt(max(distance2, 1e-10f)) - nearBias) / (1.0f - nearBias));
                if (j<=4 && radius>0)
                    horizon = max(horizon, elevation * elevation * saturate(1.0f - distance2 / (search * search)));
#if ANT_SCREEN_DIFFUSE
                // Keep only one visible source in each angular sector.
                const float cover = elevation*elevation * saturate(1 - distance2/(6.25f*search*search)) *
                    smoothstep(.00005f,.002f,distance2);
                if (cover > support)
                {
                    support = cover;
                    hit = samplePixel;
                    hitDepth = d;
                    hitZ = p.z + delta.z;
                }
#endif
            }
#if ANT_SCREEN_DIFFUSE
            [branch] if (support > .003f)
                bounce += support * ReadBounce(hit, size, hitDepth, hitZ);
#endif
            obscured += horizon;
        }
    }
    bounce *= OcclusionControls.w / 8.0f;
    return saturate(1.0f - obscured * (OcclusionControls.y / 8.0f));
}

float ContactVisibility(int2 size, float3 p, float3 n, float clipW)
{
    const float3 dir = SunDirectionView.xyz;
    const float cosine = dot(n,dir);
    if (OcclusionControls.z <= 0.0f || cosine <= 0.0f)
        return 1.0f;
    const float pixelFootprint = 2.0f * clipW / max(1e-4f, abs(OcclusionProjection[1][1]) * size.y);
    // Stay inside a local screen footprint. At portrait distances a fixed
    // sixteen-centimetre ray can cross the whole face in twelve sparse taps.
    const float extent = min(OcclusionControls.z, 42.0f * pixelFootprint);
    const float bias = clamp(pixelFootprint * 0.5f, 0.00028f, max(0.00028f, extent * 0.06f));
    const float thickness = extent * 0.14f + bias;
    float cover = 0.0f;
    [loop] for (uint j = 1; j <= 12; ++j)
    {
        const float step = float(j) / 12.0f;
        const float t = step * (.42f + .58f*step);
        const float3 ray = p + n * bias + dir * (extent * t);
        const float4 projected = mul(float4(ray, 1), OcclusionProjection);
        if (projected.w <= 1e-5f) break;
        const float2 uv = projected.xy / projected.w * float2(.5f,-.5f) + .5f;
        if (any(uv <= 0) || any(uv >= 1)) break;
        const int2 pixel = int2(uv * size);
        const float d = CameraDepth.Load(int3(pixel,0));
        if (d >= 1.0f) continue;
        const float3 samplePos = PositionAt(pixel, d, size);
        const float gap = ray.z - samplePos.z;
        // Reject coplanar samples and large depth discontinuities (the back wall of an
        // unrelated foreground silhouette). Off-screen rays retain the VSM result.
        const float hit = saturate(gap / bias) * saturate((thickness - gap) / (0.45f * thickness)) *
            saturate((dot(samplePos - p, n) - bias) / bias);
        const float2 edge = min(uv, 1.0f - uv) * size;
        cover = max(cover, hit * saturate(min(edge.x,edge.y) * .25f) * saturate((1.05f - t) * 5.0f));
    }
    return 1.0f - cover * smoothstep(.0f,.22f,cosine);
}

[numthreads(8,8,1)]
void CSMain(uint3 thread : SV_DispatchThreadID)
{
    uint width,height;
    CameraDepth.GetDimensions(width,height);
    const uint2 size = uint2(width,height), halfSize = (size + 1u) / 2u;
    if (any(thread.xy >= halfSize)) return;
    if (all(thread.xy == 0))
        OcclusionOutput.Store4(0, uint4(halfSize, ANT_SCREEN_DIFFUSE ? 12u : 8u, 0u));
    const int2 base = int2(thread.xy * 2u);
    int2 pixel = base;
    float depth = CameraDepth.Load(int3(pixel,0));
    [unroll] for (uint i = 1; i < 4; ++i)
    {
        const int2 cell = min(base + int2(i & 1u, i >> 1u), int2(size) - 1);
        const float d = CameraDepth.Load(int3(cell,0));
        if (d < depth) { depth = d; pixel = cell; }
    }
    float z = 0.0f;
    float2 visibility = 1.0f;
    float4 bounce = 0;
    if (depth < 1.0f)
    {
        const float3 p = PositionAt(pixel, depth, size);
        const float3 n = SurfaceNormal(pixel, size, p);
        const float w = max(1e-5f, mul(float4(p,1), OcclusionProjection).w);
        z = p.z;
        visibility.x = AmbientVisibility(pixel, size, p, n, w, bounce);
        visibility.y = ContactVisibility(size, p, n, w);
    }
    const uint2 packed = uint2(round(saturate(visibility) * 65535.0f));
    const uint address = 16u + (thread.y * halfSize.x + thread.x) * (ANT_SCREEN_DIFFUSE ? 12u : 8u);
    OcclusionOutput.Store2(address,uint2(asuint(z), packed.x | (packed.y << 16u)));
#if ANT_SCREEN_DIFFUSE
    // Square-root companding keeps dark gradients smooth in one extra word.
    const uint4 rgbw = uint4(round(255*sqrt(saturate(bounce))));
    OcclusionOutput.Store(address+8u,rgbw.x | rgbw.y<<8u | rgbw.z<<16u | rgbw.w<<24u);
#endif
}
