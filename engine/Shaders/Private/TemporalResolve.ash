cbuffer TemporalView : register(b0)
{
    row_major float4x4 ClipToPrevious;
    float4 DepthTransform;
    float4 PixelStepAndJitter;
    float4 TemporalControls;
};
Texture2D<float4> CurrentColor : register(t0);
Texture2D<float> CurrentDepth : register(t1);
Texture2D<float4> PreviousColor : register(t2);
// Pixel displacement, previous linear depth and confidence from submitted poses.
// A cleared texel keeps the analytic camera transform.
Texture2D<float4> ObjectMotion : register(t3);
SamplerState HistorySampler : register(s0);

float3 ToYCoCg(float3 v)
{
    return float3(dot(v, float3(.25f,.5f,.25f)), (v.r - v.b) * .5f, (2*v.g-v.r-v.b)*.25f);
}
float3 ToRGB(float3 c) { return float3(c.x+c.y-c.z,c.x+c.z,c.x-c.y-c.z); }

// Thin, forward-facing tissue has a longer transport distance for red than
// for green or blue. Reject unrelated materials and disjoint depth layers.
// Gather before the temporal blend so the diffusion radius cannot grow over time.
float3 TissueLighting(int2 pixel, float4 sampleAtCenter, float linearZ)
{
    const bool portrait = sampleAtCenter.a < -1;
    const float strength = saturate((-sampleAtCenter.a - (portrait ? 1.0f : 0.0f)) * 2.55f);
    const float radius = min(17.f, TemporalControls.w / max(.06f, linearZ));
    if (strength <= 0 || radius < .65f || linearZ <= 0) return sampleAtCenter.rgb;
    float3 sum = sampleAtCenter.rgb;
    float3 weight = 1;
    [unroll] for (uint k = 0; k < 16; ++k)
    {
        const float t = (k+.5f) / 16.f;
        const float phi = k * 2.39996323f;
        const float r = .12f + .88f*t;
        const int2 q = pixel + int2(round(radius*r*float2(cos(phi),sin(phi))));
        const float4 other = CurrentColor.Load(int3(q,0));
        const float raw = CurrentDepth.Load(int3(q,0));
        const float z = DepthTransform.x / (raw - DepthTransform.y);
        const float continuity = saturate(1-abs(z-linearZ)/(.002f+.002f*radius*r));
        const float3 falloff = exp2(-float3(2.37f,6.83f,12.54f)*r*r);
        const bool compatible = other.a < 0 && (other.a < -1) == portrait;
        const float3 w = falloff * continuity * float(compatible);
        sum += other.rgb*w;
        weight += w;
    }
    float3 soft = sum/weight;
    if (portrait)
    {
        // Keep small positive highlights, pores and the sharp value transition at the lips.
        float3 high = sampleAtCenter.rgb-soft;
        float detail = dot(high,float3(.2126f,.7152f,.0722f));
        soft += .48f*detail+.36f*max(0,high);
    }
    return max(0,lerp(sampleAtCenter.rgb, soft, strength * smoothstep(.65f,2.1f,radius) * float3(.82f,.67f,.54f)));
}

// Separable Catmull-Rom reprojection collapsed to five bilinear taps.
// Leave the linear depth sample untouched for disocclusion tests. Drop a
// negative lobe when it straddles a different surface or a glass layer.
float3 ReconstructHistory(float2 uv, float2 invSize, float referenceDepth, float tolerance)
{
    const float2 p=uv/invSize-.5f;
    const float2 base=floor(p);
    const float2 f=p-base;
    const float2 left=-.5f*f*(1-f)*(1-f);
    const float2 right=-.5f*f*f*(1-f);
    const float2 central=1-left-right;
    const float2 shift=(f*(.5f+f*(2-1.5f*f)))/central;
    const float2 m=(base+.5f+shift)*invSize;
    const float2 a=(base-.5f)*invSize, b=(base+2.5f)*invSize;
    const float3 center=PreviousColor.SampleLevel(HistorySampler,m,0).rgb;
    const float4 samples[4]={
        PreviousColor.SampleLevel(HistorySampler,float2(a.x,m.y),0),
        PreviousColor.SampleLevel(HistorySampler,float2(b.x,m.y),0),
        PreviousColor.SampleLevel(HistorySampler,float2(m.x,a.y),0),
        PreviousColor.SampleLevel(HistorySampler,float2(m.x,b.y),0)};
    const float4 kernel=float4(left.x,right.x,left.y,right.y)*central.yyxx;
    float3 sum=center;
    [unroll] for (uint i=0;i<4;++i)
    {
        const float valid=1-smoothstep(tolerance,2*tolerance,abs(samples[i].w-referenceDepth));
        sum+=(samples[i].rgb-center)*kernel[i]*valid;
    }
    return max(0,sum);
}

float4 PSMain(float4 position : SV_POSITION) : SV_TARGET
{
    const int2 pixel = int2(position.xy);
    const float2 invSize = PixelStepAndJitter.xy;
    const float2 uv = position.xy * invSize;
    const float2 jitter = PixelStepAndJitter.zw;
    const float d = CurrentDepth.Load(int3(pixel, 0));
    const float linearZ = d >= 1 ? 0 : min(65000.0f, DepthTransform.x / (d - DepthTransform.y));
    const float4 rawColor = CurrentColor.Load(int3(pixel, 0));
    float3 center = rawColor.rgb;
    [branch] if (rawColor.a < 0 && TemporalControls.w > 0)
        center = TissueLighting(pixel, rawColor, linearZ);
    if (TemporalControls.z == 0) return float4(center, linearZ);
    const float2 sampleUV = uv + jitter * invSize;
    const float3 filtered = max(0, CurrentColor.SampleLevel(HistorySampler, sampleUV, 0).rgb + center-rawColor.rgb);
    const float3 current = lerp(center, filtered, .72f);
    if (TemporalControls.x == 0) return float4(filtered, linearZ);
    const float4 previous = mul(float4(uv * float2(2,-2) + float2(-1,1), linearZ==0 ? DepthTransform.y : d, 1), ClipToPrevious);
    float4 surfaceMotion = 0;
    [branch] if (DepthTransform.z > 0)
        surfaceMotion = ObjectMotion.Load(int3(pixel,0));
    if (surfaceMotion.w < 0) return float4(filtered,linearZ);
    const bool hasVelocity = surfaceMotion.w > 0;
    const bool glass = hasVelocity && surfaceMotion.w < .75f;
    const float2 oldUV = hasVelocity ? uv + surfaceMotion.xy * invSize :
        previous.xy / max(.001f, previous.w) * float2(.5,-.5) + .5f;
    if ((!hasVelocity && previous.w <= 0) || any(oldUV < invSize*.5f) || any(oldUV > 1 - invSize*.5f))
        return float4(current, linearZ);

    const float expected = hasVelocity && !glass ? surfaceMotion.z : previous.w * linearZ;
    float4 history = PreviousColor.SampleLevel(HistorySampler, oldUV, 0);
    // A subpixel hair or eyelid should not inherit an interpolated depth
    // halfway between a character and the building behind it. Reconstruct
    // from only the matching previous surface, or reject an uncovered pixel.
    [branch] if (hasVelocity && !glass && abs(history.a - expected) > .008f + .004f * expected)
    {
        const float2 at = oldUV / invSize - .5f;
        const int2 firstPixel = int2(floor(at));
        const float2 f = frac(at);
        const int2 lastPixel = int2(round(1.0f/invSize))-1;
        float4 sum = 0;
        float support = 0;
        [unroll] for (int t=0; t<4; ++t)
        {
            const int2 offset = int2(t & 1, t >> 1);
            const float4 sampleValue = PreviousColor.Load(int3(clamp(firstPixel + offset,0,lastPixel),0));
            const float2 w = lerp(1-f, f, float2(offset));
            const float tolerance = .01f + .006f * expected;
            const float accepted = 1-smoothstep(tolerance,2.5f*tolerance,abs(sampleValue.a - expected));
            sum += sampleValue * (w.x * w.y * accepted);
            support += w.x * w.y * accepted;
        }
        if (support < .10f) return float4(filtered,linearZ);
        history = sum / support;
    }
    const float2 delta = (uv-oldUV) / invSize;
    const float motion = length(delta);
    const float error = abs(history.a - expected);
    const float limit = .016f + expected * .009f;
    float reject = linearZ==0 ? float(history.a>0) : smoothstep(limit, 3*limit, error);
    [branch] if (!glass && !hasVelocity && linearZ>0 && error<limit && motion>.035f)
    {
        const float3 sharper=ReconstructHistory(oldUV,invSize,expected,limit);
        const float confidence=(1-smoothstep(.25f*limit,limit,error))*smoothstep(.035f,.8f,motion);
        history.rgb=lerp(history.rgb,sharper,.74f*confidence);
    }
    const float inPlace = 1 - smoothstep(.035f,.62f,motion);
    // At a static silhouette the jittered centre can alternate between two
    // surfaces. Rejecting history on each crossing restarts the edge's coverage
    // estimate every eight frames. Keep it only when the previous surface is
    // still present in the current depth neighbourhood, with subpixel motion.
    // Glass motion is measured on the pane, but the history alpha still
    // belongs to the opaque background. Let its subpixel coverage survive
    // a jitter step only when a neighbouring depth supports it.
    [branch] if ((!hasVelocity || glass) && reject > 0 && inPlace > 0)
    {
        float mismatch = 1;
        [unroll] for (int tap = 0; tap < 4; ++tap)
        {
            const int2 shift = tap < 2 ? int2(tap*2-1,0) : int2(0,(tap-2)*2-1);
            const int2 q = clamp(pixel+shift,0,int2(round(1 / invSize))-1);
            const float raw = CurrentDepth.Load(int3(q,0));
            const float z = raw >= 1 ? 0 : min(65000.f,DepthTransform.x / (raw-DepthTransform.y));
            const float expectedZ = z*(ClipToPrevious[3][3]+raw*ClipToPrevious[2][3] +
                dot(uv * float2(2,-2) + float2(-1,1), float2(ClipToPrevious[0][3],ClipToPrevious[1][3])));
            const float slack = .019f+.012f*expectedZ;
            mismatch = min(mismatch,smoothstep(slack,2.6f*slack,abs(expectedZ-history.a)));
        }
        reject *= lerp(1.f,mismatch,inPlace);
    }
    // The history is clipped along the color vector so chroma doesn't drift.
    const int2 last = int2(round(1 / invSize)) - 1;
    float3 low = ToYCoCg(center), high = low;
    float3 first = low, second = low * low;
    [unroll] for (int y=-1;y<=1;++y)
    [unroll] for (int x=-1;x<=1;++x)
    {
        if (x == 0 && y == 0) continue;
        const float3 c = ToYCoCg(CurrentColor.Load(int3(clamp(pixel+int2(x,y),0,last),0)).rgb);
        low = min(low,c);
        high = max(high,c);
        first += c;
        second += c*c;
    }
    first /= 9;
    const float3 sigma = sqrt(max(second/9 - first*first,0));
    const float width = lerp(lerp(2.15f,1.24f,saturate(motion*.125f)),2.86f,inPlace);
    const float3 lo = max(low,first - width*sigma);
    const float3 hi = min(high,first + width*sigma);
    const float3 mid = .5f*(lo+hi);
    // Account for subpixel sampling of a stationary high-frequency surface.
    // A fixed RGB tolerance alone collapses on bright, nearly neutral trim.
    // Scale only with local contrast, and only for a supported static depth.
    const float stationary = inPlace * (1 - reject);
    const float edgeSupport = saturate((high.x-low.x) / (.10f+first.x));
    const float slack = stationary * (.0025f + min(.016f,.025f * max(first.x,0))) * edgeSupport;
    const float3 extent = .5f*(hi-lo)+.0015f+float3(slack,.55f*slack,.55f*slack);
    const float3 offset = ToYCoCg(history.rgb) - mid;
    const float3 unit = abs(offset)/extent;
    const float peak = max(unit.x,max(unit.y,unit.z));
    const float3 valid = max(0,ToRGB(mid + offset / max(peak,1)));
    const float fast = saturate(motion*.045f);
    // A moving highlight and an uncovered silhouette should recover faster
    // than a stationary low-contrast patch. Work in unexposed scene light.
    const float lum = ToYCoCg(current).x, oldLum = ToYCoCg(valid).x;
    const float contrast = abs(lum-oldLum)/(.08f+max(lum,oldLum));
    // Repeated high-contrast coverage within the colour box is not a
    // transient. A changed material or uncovered object still clips out.
    const float edge = smoothstep(.085f,.38f,(high.x-low.x)/(.09f+first.x));
    const float stable = inPlace*edge;
    const float transient = smoothstep(.19f,.69f,contrast)*saturate(motion*.3f+.33f)*(1-stable);
    const float movingBase = lerp(.078f,.31f,fast);
    const float quiet = lerp(.047f,.025f,edge);
    const float base = lerp(movingBase,quiet,stationary*(1.0f-smoothstep(.12f,.44f,contrast)*(1-edge)));
    const float weight = max(TemporalControls.y,lerp(base,.66f,transient));
    const float responsive = glass ? .65f * smoothstep(.25f,3.0f,motion) : 0.0f;
    const float distrust = max(max(reject, responsive), smoothstep(1.4f, 5, peak));
    // Clamp disocclusions to the current reconstructed sample. Never smear the
    // previous sky across a silhouette. History depth always comes from this view.
    const float3 color = lerp(lerp(valid,current,weight),filtered,distrust);
    return float4(color, linearZ);
}
