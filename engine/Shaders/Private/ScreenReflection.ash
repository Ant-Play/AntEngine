// The previous submitted linear HDR buffer carries view-space z in alpha.
// Trace in its camera space, bracket the first depth crossing and reject gaps.
// No visibility information is inferred outside the viewport.
Texture2D<float4> RadianceHistory : register(t17);

float3 ResolveScreenReflection(float3 position, float3 ray, float roughness, float3 fallback)
{
    [branch] if ((LightingOptions.w & 512u) == 0u || roughness >= .46f) return fallback;
    // During the transparent pass t17 can hold this frame's pre-glass image.
    // Its depth belongs to the current, jittered camera, not the history camera.
    const bool current = (LightingOptions.w & 1024u) != 0u;
    const float4 start = current ? mul(float4(position, 1), ViewProjection) :
        mul(float4(position, 1), PreviousViewProjection);
    const float4 delta = current ? mul(float4(ray, 0), ViewProjection) :
        mul(float4(ray, 0), PreviousViewProjection);
    if (start.w < .04f) return fallback;
    const float2 size = ViewportSize.xy;
    const float2 origin = start.xy / start.w * float2(.5f,-.5f) + .5f;
    // Only accept a reflection if the receiver itself was visible in the
    // preceding view. A farther depth may belong to a pane's background.
    const float2 originEdge = min(origin, 1.0f-origin);
    if (any(originEdge <= 0)) return fallback;
    const float priorZ = RadianceHistory.Load(int3(int2(origin*size),0)).w;
    const float slack = .034f + .015f * start.w;
    const float receiverVisible = priorZ > 0 ? 1.0f-smoothstep(slack,3*slack,start.w-priorZ) : 1.0f;
    const float sourceConfidence = receiverVisible * smoothstep(0.0f,.045f,min(originEdge.x,originEdge.y));
    if (sourceConfidence <= .001f) return fallback;
    // Walk in projected pixels, converting each step back to metres by
    // perspective division. This keeps fine trim visible when a ray grazes the
    // camera. An invalid or off-screen segment has no screen contribution.
    const float2 projectionRate = .5f * size * (delta.xy - delta.w*start.xy/start.w);
    const float rate = length(projectionRate);
    if (rate < .005f) return fallback;
    const float bias = max(.02f,start.w*.0035f);
    float advance = max(1.35f,rate*bias / max(start.w+bias*delta.w,.04f));
    float last = 0;
    bool foundFront = false;
    // Issue neighboring ray queries together. Consume depth in order, then
    // refine the first crossing outside the loop to reconverge pixel lanes.
    float crossing = 0;
    [loop] for (uint block = 0; block < 22; block += 4)
    {
        float4 offsets;
        [unroll] for (uint k=0; k<4; ++k)
        {
            offsets[k] = advance;
            advance += clamp(advance*.303f,1.88f,76.0f);
        }
        const float4 den = rate - offsets*delta.w;
        const float4 distances = offsets*start.w/max(.001f,den);
        float4 gaps;
        uint valid = 0u, fronts = 0u, positive = 0u;
        [unroll] for (uint j=0;j<4;++j)
        {
            const float4 clip = start + distances[j] * delta;
            const float2 sampleUV = clip.xy/max(clip.w,.04f)*float2(.5f,-.5f)+.5f;
            const int2 at = min(int2(saturate(sampleUV)*size),int2(size)-1);
            const float depth = RadianceHistory.Load(int3(at,0)).w;
            gaps[j] = clip.w-depth;
            const bool inside = den[j]>.001f && clip.w>=.04f && distances[j]<=24.0f &&
                all(sampleUV>=0) && all(sampleUV<1) && block+j<22;
            positive |= uint(gaps[j]>=0)<<j;
            valid |= uint(inside)<<j;
            fronts |= uint(depth<=0 || gaps[j]<-.004f)<<j;
        }
        const uint firstInvalid = firstbitlow((~valid)&31u);
        const uint usable = (1u<<firstInvalid)-1u;
        const uint behind = (~fronts) & usable & positive;
        // Two's complement sets all bits at and above the lowest front.
        // A sample cannot be both in front and behind.
        const uint afterFront = foundFront ? 15u : (fronts | (0u-fronts));
        const uint hitMask = behind & afterFront;
        if (hitMask)
        {
            const uint first = firstbitlow(hitMask);
            if (first>0) last = distances[(first-1)&3u];
            crossing = distances[first];
            break;
        }
        if (firstInvalid<4) break;
        foundFront = foundFront || fronts!=0;
        last = distances.w;
    }
    [branch] if (crossing>0)
    {
        float2 uv = 0;
        float lo = last, hi = crossing;
        float4 hit = 0;
        float error = 1e4f;
        [unroll] for (uint j = 0; j < 5; ++j)
        {
            const float t = j == 0 ? hi : .5f * (lo + hi);
            const float4 p = start + t * delta;
            const float2 at = p.xy / max(p.w, .001f) * float2(.5f,-.5f) + .5f;
            const float4 surface = RadianceHistory.Load(int3(int2(at * size), 0));
            if (surface.w > 0 && p.w >= surface.w)
            {
                hi = t;
                error = p.w - surface.w;
                hit = surface;
                uv = at;
            }
            else lo = t;
        }
        if (hit.w <= 0 || error >= 1e3f) return fallback;
        // A history texel on the wrong side of a silhouette may pass a
        // depth crossing. Reject the unsupported end of the local plane.
        const int2 center = int2(uv*size);
        const int2 lastPixel = int2(size)-1;
        const float dx = RadianceHistory.Load(int3(min(center+int2(1,0),lastPixel),0)).w;
        const float dy = RadianceHistory.Load(int3(min(center+int2(0,1),lastPixel),0)).w;
        const float agreement = 1 - smoothstep(.015f,.065f,max(abs(dx-hit.w),abs(dy-hit.w))/hit.w);
        const float2 edge = min(uv,1.0f-uv);
        const float tolerance = .026f + .009f * hit.w + .012f * hi;
        const float fade = sourceConfidence * (.16f + .84f*agreement) * smoothstep(0.0f,.08f,min(edge.x,edge.y))
            * (1.0f - smoothstep(.24f,.46f,roughness))
            * (1.0f - smoothstep(.3f*tolerance,tolerance,error))
            * smoothstep(2.0f,11.0f,length((uv-origin)*size))
            * (1.0f - smoothstep(12.0f,24.0f,hi));
        if (fade <= .001f) return fallback;
        // Keep the hit continuous inside a texel. Nearest point taps
        // changed all four neighbours at once as the camera jittered.
        // An explicit level is required in a divergent reflection ray.
        const float radius = clamp(roughness*roughness*hi*size.y/max(1.0f,hit.w)*.12f, .5f, 4.0f);
        const float2 halfTexel = .5f / size;
        const float4 middle = RadianceHistory.SampleLevel(EnvironmentSampler,clamp(uv,halfTexel,1-halfTexel),0);
        const float valid = 1.0f-smoothstep(.35f*tolerance,tolerance,abs(middle.w-hit.w));
        float3 sum = lerp(hit.rgb,middle.rgb,valid) * 2;
        float weight = 2;
        [unroll] for (int k=0;k<4;++k)
        {
            const float2 shift = float2((k&1)?1:-1,(k&2)?1:-1) * radius;
            const float4 o = RadianceHistory.SampleLevel(EnvironmentSampler,
                clamp(uv+shift/size,halfTexel,1-halfTexel),0);
            const float w = 1.0f-smoothstep(.35f*tolerance,tolerance,abs(o.w-hit.w));
            sum += w * o.rgb;
            weight += w;
        }
        const float3 trace = sum / weight;
        const float peak = max(trace.r,max(trace.g,trace.b));
        const float3 bounded = trace / (1.0f + max(peak-5.0f,0.0f)*.07f);
        // An isolated hit at a broken silhouette gets less influence than
        // a footprint supported by neighboring samples at matching depth.
        const float support = smoothstep(1.5f,5.5f,weight);
        return lerp(fallback, bounded / max(SkyColorAndIntensity.w, .001f), .86f * fade * lerp(.45f,1.0f,support));
    }
    return fallback;
}
