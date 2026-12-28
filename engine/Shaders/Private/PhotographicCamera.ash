// Camera response operates after the linear HDR history has been saved.
// The reflected image and the GI gather therefore never feed on sensor bloom,
// display contrast, focus blur, or a prior exposure correction.
cbuffer CameraSettings : register(b0)
{
    float4 MeterSettings; // exposure bias, automatic range in EV, response, history valid
    float4 LensSettings; // glow, edge falloff, focus distance in metres, f number
    float4 GateSettings; // reciprocal width/height, focal length and vertical gate in metres
};
Texture2D<float4> LensScene : register(t0);
RWByteAddressBuffer LightMeter : register(u0);
ByteAddressBuffer MeterReading : register(t1);
Texture2D<float4> Diffusion : register(t2);
SamplerState LensFilter : register(s0);

groupshared uint LightHistogram[64];

float Luma(float3 rgb) { return dot(rgb,float3(.2126f,.7152f,.0722f)); }

[numthreads(16,16,1)]
void CSMeter(uint3 group : SV_GroupThreadID, uint lane : SV_GroupIndex)
{
    if (lane < 64) LightHistogram[lane]=0;
    GroupMemoryBarrierWithGroupSync();
    // Fixed stratification prevents the metering pattern itself from pulsing.
    uint width,height;
    LensScene.GetDimensions(width,height);
    [unroll] for (uint j=0;j<4;++j)
    [unroll] for (uint i=0;i<4;++i)
    {
        const float2 uv=(float2(group.xy+uint2(i,j)*16)+.5f)/64;
        const float4 v=LensScene.Load(int3(uint2(uv*uint2(width,height)),0));
        const float2 q=(uv-.5f)*2;
        const float weight=1+4*saturate(1-dot(q,q));
        const float stop=log2(max(Luma(v.rgb),.000244140625f));
        const uint bucket=uint(clamp(floor((stop+12)*4),0,63));
        // Bright sky counts toward exposure, but cannot overwhelm the foreground.
        InterlockedAdd(LightHistogram[bucket],uint(round(weight*(v.a>0 ? 8 : 2))));
    }
    GroupMemoryBarrierWithGroupSync();
    if (lane!=0) return;
    uint total=0;
    [loop] for(uint k=0;k<64;++k) total+=LightHistogram[k];
    const float lo=total*.10f, hi=total*.91f;
    float prefix=0;
    float average=0, highlight=0;
    const float tailStart=total*.86f, tailEnd=total*.99f;
    [loop] for(uint b=0;b<64;++b)
    {
        const float end=prefix+LightHistogram[b];
        const float count=max(0,min(end,hi)-max(prefix,lo));
        const float level=.25f*(b+.5f)-12;
        average+=count*level;
        highlight+=max(0,min(end,tailEnd)-max(prefix,tailStart))*level;
        prefix=end;
    }
    average/=max(1,hi-lo);
    const float range=MeterSettings.y;
    // Roll back some positive gain when a bright window shares the view
    // with a dark interior. Ignore the brightest percent (e.g. pendant bulbs).
    highlight/=max(1,tailEnd-tailStart);
    const float middle=clamp(log2(.172f)-average,-range,range);
    const float headroom=clamp(highlight+middle-.95f,0.0f,1.8f);
    const float target=middle-min(max(0.0f,middle),.24f*headroom);
    float correction=target;
    [branch] if(MeterSettings.w>0 && range>0)
    {
        const float last=asfloat(LightMeter.Load(0));
        // Brighter surroundings cause the faster response.
        const float rate=(target<last?4.1f:1.85f)*MeterSettings.z;
        const float delta=target-last;
        correction=clamp(last+delta*(1-exp2(-rate))*smoothstep(.012f,.098f,abs(delta)),-range,range);
    }
    LightMeter.Store4(0,asuint(float4(correction,exp2(correction+MeterSettings.x),average,target)));
}

float4 PSScatter(float4 position : SV_POSITION) : SV_TARGET
{
    const float2 uv=position.xy/ceil(.25f/GateSettings.xy);
    const float gain=asfloat(MeterReading.Load(4));
    float3 accumulated=0;
    float logLight=0;
    [unroll] for(uint j=0;j<4;++j)
    {
        const float2 delta=float2(j&1?1:-1,j&2?1:-1)*GateSettings.xy;
        const float3 c=LensScene.SampleLevel(LensFilter,uv+delta,0).rgb*gain;
        const float luminance=Luma(c);
        // Store a bounded log-luminance guide alongside scatter. A lamp
        // narrower than this footprint cannot set the local exposure.
        logLight+=clamp(log2(max(luminance, .000244140625f)), -9.0f, 2.0f);
        const float shoulder=smoothstep(.61f,1.97f,luminance);
        accumulated+=max(0,c)*shoulder/(1+.13f*luminance);
    }
    return float4(.25f*accumulated,.25f*logLight);
}

float3 LensSample(float2 uv,float4 center)
{
    const float focus=LensSettings.z;
    const float f=GateSettings.z;
    if (focus<=f+.001f) return center.rgb;
    // Thin lens: image-side blur diameter = f^2 |z-u| / (N z (u-f)).
    const float blur=abs(1-focus/max(center.a<=0?65000:center.a,.02f)) *
        f*f / (max(LensSettings.w,.8f)*(focus-f));
    const float radius=min(5.0f,.5f*blur/(GateSettings.w*GateSettings.y));
    if(radius<.58f) return center.rgb;
    float3 sum=center.rgb;
    float mass=1;
    [unroll] for(int i=0;i<8;++i)
    {
        const float phi=(i+.5f)*.785398163f;
        const float2 sampleAt=uv+float2(cos(phi),sin(phi))*radius*GateSettings.xy*.726f;
        const float4 p=LensScene.SampleLevel(LensFilter,sampleAt,0);
        const float depth=center.a>0?center.a:65000;
        const float sampleDepth=p.a>0?p.a:65000;
        const float weight=saturate(1-abs(depth-sampleDepth)/max(.21f,.12f*depth));
        sum+=p.rgb*weight;
        mass+=weight;
    }
    return lerp(center.rgb,sum/mass,smoothstep(.58f,1.16f,radius));
}

// The range weight is symmetric in exposure stops. An intense window
// must not darken an unrelated foreground surface (or vice versa).
float4 LensTap(float2 uv, float reference, inout float2 adaptation)
{
    const float4 sampleValue = Diffusion.SampleLevel(LensFilter,uv,0);
    const float delta = sampleValue.w-reference;
    const float range = rcp(1.0f + .42f*delta*delta);
    adaptation += float2(sampleValue.w,1.0f)*(range*range);
    return sampleValue;
}

float4 PSFilm(float4 position : SV_POSITION) : SV_TARGET
{
    const float2 uv=position.xy*GateSettings.xy;
    const float gain=asfloat(MeterReading.Load(4));
    const float4 source=LensScene.Load(int3(int2(position.xy),0));
    float3 irradiance=max(0,LensSample(uv,source)*gain);
    const float4 local=Diffusion.SampleLevel(LensFilter,uv,0);
    float2 adaptation=float2(local.a,1.0f)*1.5f;
    float3 scatter=local.rgb*.26f;
    float3 outer=0;
    const float2 stepUV=float2(GateSettings.x/GateSettings.y,1);
    [unroll] for(uint j=0;j<6;++j)
    {
        const float phi=1.04719755f*j;
        const float2 d=stepUV*float2(cos(phi),sin(phi));
        scatter+=LensTap(uv+d*.0042f,local.a,adaptation).rgb*.089f;
        outer+=LensTap(uv+d*.0124f,local.a,adaptation).rgb*.041f;
    }
    // Adapt the broad field gently and restore contrast over textured
    // midtones. Detail gain fades before a high-contrast silhouette.
    const float logKey=adaptation.x/adaptation.y;
    const float logY=log2(max(Luma(irradiance),.000244140625f));
    const float detail=logY-logKey;
    const float micro=detail*(1.0f-smoothstep(.42f,1.9f,abs(detail)));
    const float latitude=clamp((-2.55f-logKey)*.079f,-.17f,.265f);
    const float textureGain=smoothstep(-8,-4.5f,logY)*(1-smoothstep(.6f,2,logY));
    irradiance*=exp2(latitude + .165f*micro*textureGain);
    // The outer scattering ring carries a little more long-wavelength
    // light. Cap the source density before the lens shoulder is applied.
    const float3 halo = scatter+outer*float3(1.25f,1.04f,.88f);
    irradiance+=halo*LensSettings.x*(1.0f+1.3f*smoothstep(.14f,1.35f,Luma(halo)));
    const float2 axis=(uv-.5f)*2;
    irradiance*=1-LensSettings.y*saturate(dot(axis,axis)*.49f);

    // Compress luminous colours as a vector. A mild channel shoulder keeps
    // warm filaments and chrome glints while reducing clipping at the gamut edge.
    const float y=Luma(irradiance);
    const float toe=1-smoothstep(.0f,.18f,y);
    const float3 c=irradiance;
    float3 response=c*(2.10f*c+.086f+.071f*toe)/(c*(2.10f*c+.638f)+.201f);
    const float luminance=Luma(response);
    const float peak=max(c.x,max(c.y,c.z));
    const float saturation=.945f-.205f*smoothstep(.82f,5.f,peak);
    response=lerp(luminance.xxx,response,saturation);
    // A small complementary split in the display transform. Normalize to
    // the incoming luminance so exposure is unaffected by white balance.
    const float3 grade = lerp(float3(.948f,1.012f,1.083f),float3(1.045f,1.007f,.954f),
                              smoothstep(.05f,.66f,luminance));
    const float3 balanced = response*grade;
    response=lerp(response,balanced*luminance/max(1.e-6f,Luma(balanced)),
                  smoothstep(0,.025f,luminance)*(1-smoothstep(.67f,.96f,luminance)));
    return float4(saturate(response),1);
}
