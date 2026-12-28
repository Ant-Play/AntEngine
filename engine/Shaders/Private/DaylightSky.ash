#include "EnvironmentMap.ash"

cbuffer DaylightSky : register(b0)
{
    row_major float4x4 ClipToWorld;
    float4 ToSunAndIntensity;
    float4 SunColor;
    float4 ZenithAndIntensity;
    float4 Ground;
};

Texture2D<float4> SkyEnvironment : register(t0);
SamplerState SkyEnvironmentSampler : register(s0);

struct SkyVertex
{
    float4 Position : SV_POSITION;
    noperspective float2 ClipXY : TEXCOORD0;
};

SkyVertex VSMain(uint vertex : SV_VertexID)
{
    const float2 corner = float2((vertex << 1) & 2, vertex & 2);
    SkyVertex output;
    output.ClipXY = corner * float2(2, -2) + float2(-1, 1);
    output.Position = float4(output.ClipXY, 1.0f, 1.0f);
    return output;
}

float3 SkyViewDirection(float2 clipXY)
{
    // Ant uses a left-handed view and [0,1] clip depth. Subtract in
    // homogeneous form so a projection with an infinite far plane is valid.
    const float4 nearPoint = mul(float4(clipXY, 0.0f, 1.0f), ClipToWorld);
    const float4 farPoint = mul(float4(clipXY, 1.0f, 1.0f), ClipToWorld);
    const float3 viewRay = farPoint.xyz * nearPoint.w - nearPoint.xyz * farPoint.w;
    return viewRay * rsqrt(max(dot(viewRay, viewRay), 1e-16f));
}

float SunDiscAndHalo(float3 direction, float sunDot, float sunVisible)
{
    // Angular size stays fixed under zoom and viewport resizing.
    const float angularDistance = length(cross(direction, ToSunAndIntensity.xyz));
    const float edge = max(0.0005f, 0.48f * fwidth(angularDistance));
    const float discRadius = 0.00785f;
    const float disc = (1.0f - smoothstep(max(0.0f, discRadius - edge), discRadius + edge, angularDistance)) *
        step(0.999f, sunDot) * smoothstep(-0.004f, 0.004f, direction.z);
    const float halo = pow(sunDot, 96.0f) * saturate(1.0f + direction.z * 12.0f);
    return ToSunAndIntensity.w * sunVisible * (disc * 2.0f + halo * 0.08f);
}

float4 PSMain(SkyVertex input) : SV_TARGET
{
    const float3 direction = SkyViewDirection(input.ClipXY);
    const float elevation = direction.z;
    const float3 zenith = max(ZenithAndIntensity.rgb, 0.0f);
    const float3 sunTint = max(SunColor.rgb, 0.0f);
    const float sunVisible = smoothstep(-0.006f, 0.012f, ToSunAndIntensity.z);
    const float sunDot = saturate(dot(direction, ToSunAndIntensity.xyz));
    const float luminance = dot(zenith, float3(0.2126f, 0.7152f, 0.0722f));
    const float3 horizon = lerp(zenith, luminance.xxx * 1.34f, 0.56f) +
        sunTint * (0.10f * sunVisible * pow(sunDot, 6.0f));
    const float groundFade = pow(saturate(-elevation), 0.42f);
    const float zenithFade = pow(saturate(elevation), 0.50f);
    const float3 gradient = elevation >= 0.0f ? lerp(horizon, zenith, zenithFade) :
        lerp(horizon, max(Ground.rgb, 0.0f), groundFade);

    const float sun = SunDiscAndHalo(direction, sunDot, sunVisible);
    const float3 radiance = gradient * ZenithAndIntensity.w + sunTint * sun;
    return float4(clamp(radiance, 0.0f, 65504.0f), 1.0f);
}

float4 PSPhotographed(SkyVertex input) : SV_TARGET
{
    const float3 direction = SkyViewDirection(input.ClipXY);
    float2 uv = EnvironmentMapUv(direction, Ground.w);
    if (SunColor.w > 1.0f)
    {
        uint width, height;
        SkyEnvironment.GetDimensions(width, height);
        uv.y = clamp(uv.y / SunColor.w, .5f / height, rcp(SunColor.w) - .5f / height);
    }
    const float3 photograph = max(SkyEnvironment.SampleLevel(SkyEnvironmentSampler, uv, 0).rgb, 0.0f);
    const float sunVisible = smoothstep(-0.006f, 0.012f, ToSunAndIntensity.z);
    const float sun = SunDiscAndHalo(direction, saturate(dot(direction, ToSunAndIntensity.xyz)), sunVisible);
    const float3 radiance = photograph * ZenithAndIntensity.rgb * ZenithAndIntensity.w + max(SunColor.rgb, 0.0f) * sun;
    return float4(clamp(radiance, 0.0f, 65504.0f), 1.0f);
}
