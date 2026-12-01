#include "MeshUniforms.ash"

cbuffer ForwardLightUniformData : register(b2)
{
    float4 LightDirectionAndEnabled;
    float4 LightColorAndIntensity;
    row_major float4x4 WorldToShadowClip;
    float4 SkyColorAndIntensity;
    float4 GroundColor;
    float4 ShadowBiasAndEnabled;
    uint4 LightingOptions;
};

#if ANT_TEXTURED_BASE_COLOR
Texture2D<float4> AlbedoTexture : register(t0);
Texture2D<float4> NormalTexture : register(t1);
Texture2D<float4> OrmTexture : register(t2);
SamplerState MaterialSampler : register(s0);
#endif

Texture2D<float> ShadowMap : register(t3);
SamplerComparisonState ShadowSampler : register(s1);

struct VSInput
{
    float3 Position : POSITION;
    float2 UV : TEXCOORD0;
    float3 Normal : NORMAL;
};

struct PSInput
{
    float4 Position : SV_POSITION;
    float2 UV : TEXCOORD0;
    float3 Normal : NORMAL;
    float3 WorldPosition : TEXCOORD1;
};

float3 SafeNormalize(float3 value, float3 fallback)
{
    const float lengthSquared = dot(value, value);
    return lengthSquared > 1e-12f ? value * rsqrt(lengthSquared) : fallback;
}

PSInput VSMain(VSInput input)
{
    PSInput output;
    const float4 worldPosition = mul(float4(input.Position, 1.0f), LocalToWorld);
    output.Position = mul(worldPosition, ViewProjection);
    output.WorldPosition = worldPosition.xyz;
    output.UV = input.UV;
    output.Normal = mul(float4(input.Normal, 0.0f), NormalToWorld).xyz;
    return output;
}

float3 DecodeSrgb(float3 encoded)
{
    return lerp(encoded / 12.92f, pow((encoded + 0.055f) / 1.055f, 2.4f), step(0.04045f, encoded));
}

float3 EncodeSrgb(float3 linearColor)
{
    return lerp(linearColor * 12.92f, 1.055f * pow(linearColor, 1.0f / 2.4f) - 0.055f,
        step(0.0031308f, linearColor));
}

#if ANT_TEXTURED_BASE_COLOR
float3 ApplyNormalMap(PSInput input, float3 normal, float3 tangentNormal)
{
    // Derive the tangent frame from the rasterized position and UV. This supports
    // existing meshes without tangents and corrects for mirrored UV charts.
    const float2 dxUV = ddx(input.UV);
    const float2 dyUV = ddy(input.UV);
    const float3 dxPosition = ddx(input.WorldPosition);
    const float3 dyPosition = ddy(input.WorldPosition);
    const float determinant = dxUV.x * dyUV.y - dxUV.y * dyUV.x;
    const float orientation = determinant < 0.0f ? -1.0f : 1.0f;
    float3 tangent = (dxPosition * dyUV.y - dyPosition * dxUV.y) * orientation;
    const float3 bitangent = (dyPosition * dxUV.x - dxPosition * dyUV.x) * orientation;
    tangent -= normal * dot(normal, tangent);
    if (abs(determinant) <= 1e-10f || dot(tangent, tangent) <= 1e-12f)
    {
        return normal;
    }
    tangent = normalize(tangent);
    const float3 crossNormalTangent = cross(normal, tangent);
    const float handedness = dot(crossNormalTangent, bitangent) < 0.0f ? -1.0f : 1.0f;
    return SafeNormalize(tangent * tangentNormal.x +
        crossNormalTangent * (handedness * tangentNormal.y) + normal * tangentNormal.z, normal);
}
#endif

float SampleDirectionalShadow(float3 position, float3 geometricNormal, float3 lightDirection)
{
    if (ShadowBiasAndEnabled.w == 0.0f)
    {
        return 1.0f;
    }

    const float3 biasedPosition = position + geometricNormal * ShadowBiasAndEnabled.z;
    const float4 clip = mul(float4(biasedPosition, 1.0f), WorldToShadowClip);
    if (clip.w <= 0.0f)
    {
        return 1.0f;
    }
    const float3 ndc = clip.xyz / clip.w;
    const float2 shadowUV = ndc.xy * float2(0.5f, -0.5f) + 0.5f;
    if (any(shadowUV < 0.0f) || any(shadowUV > 1.0f) || ndc.z < 0.0f || ndc.z > 1.0f)
    {
        return 1.0f;
    }

    const float slope = 1.0f - saturate(dot(geometricNormal, lightDirection));
    const float bias = ShadowBiasAndEnabled.x + slope * ShadowBiasAndEnabled.y;
    return ShadowMap.SampleCmpLevelZero(ShadowSampler, shadowUV, ndc.z - bias);
}

float3 ComputeF0(float3 baseColor, float metallic)
{
    return lerp(float3(0.04f, 0.04f, 0.04f), baseColor, metallic);
}

float3 EvaluateDirectLight(
    float3 baseColor, float metallic, float roughness, float3 normal, float3 viewDirection,
    float3 lightDirection)
{
    const float nDotL = saturate(dot(normal, lightDirection));
    const float nDotV = max(saturate(dot(normal, viewDirection)), 1e-4f);
    const float3 halfDirection = SafeNormalize(viewDirection + lightDirection, normal);
    const float nDotH = saturate(dot(normal, halfDirection));
    const float vDotH = saturate(dot(viewDirection, halfDirection));
    const float alpha2 = roughness * roughness * roughness * roughness;
    const float denominator = nDotH * nDotH * (alpha2 - 1.0f) + 1.0f;
    const float pi = 3.14159265f;

    const float distribution = alpha2 / max(pi * denominator * denominator, 1e-6f);
    const float k = (roughness + 1.0f) * (roughness + 1.0f) / 8.0f;
    const float visibility = 0.25f / ((nDotL * (1.0f - k) + k) * (nDotV * (1.0f - k) + k));
    const float3 f0 = ComputeF0(baseColor, metallic);
    const float3 fresnel = f0 + (1.0f - f0) * pow(1.0f - vDotH, 5.0f);
    const float3 diffuse = (1.0f - fresnel) * (1.0f - metallic) * baseColor / pi;
    return (diffuse + distribution * visibility * fresnel) * nDotL;
}

float3 EvaluateEnvironmentLight(
    float3 baseColor, float metallic, float roughness, float3 normal, float3 viewDirection, float occlusion)
{
    if (SkyColorAndIntensity.w <= 0.0f)
    {
        return 0.0f;
    }

    const float normalSkyWeight = saturate(normal.z * 0.5f + 0.5f);
    const float3 reflection = reflect(-viewDirection, normal);
    const float reflectedSkyWeight = saturate(reflection.z * 0.5f + 0.5f);
    // This environment stores two colors. A wider specular lobe approaches their mean.
    const float filteredSkyWeight = lerp(reflectedSkyWeight, 0.5f, roughness * roughness);
    const float3 diffuseRadiance = lerp(GroundColor.rgb, SkyColorAndIntensity.rgb, normalSkyWeight);
    const float3 specularRadiance = lerp(GroundColor.rgb, SkyColorAndIntensity.rgb, filteredSkyWeight);

    const float3 f0 = ComputeF0(baseColor, metallic);
    const float nDotV = saturate(dot(normal, viewDirection));
    const float3 fresnel = lerp(f0, max(f0, 1.0f - roughness), pow(1.0f - nDotV, 5.0f));
    const float3 diffuseWeight = (1.0f - fresnel) * (1.0f - metallic);
    return (diffuseRadiance * baseColor * diffuseWeight + specularRadiance * fresnel) *
        (SkyColorAndIntensity.w * occlusion);
}

float4 PSMain(PSInput input) : SV_TARGET
{
    const float3 geometricNormal = SafeNormalize(input.Normal, float3(0.0f, 0.0f, 1.0f));
    float3 normal = geometricNormal;
    float4 albedo = 1.0f;
    float metallic = MaterialParameters.x;
    float roughness = MaterialParameters.y;
    float occlusion = 1.0f;

#if ANT_TEXTURED_BASE_COLOR
    const uint textureFlags = PrimitiveIds.w;
    if ((textureFlags & 1u) != 0u)
    {
        albedo = AlbedoTexture.Sample(MaterialSampler, input.UV);
    }
    if ((textureFlags & 2u) != 0u)
    {
        float3 tangentNormal = NormalTexture.Sample(MaterialSampler, input.UV).xyz * 2.0f - 1.0f;
        tangentNormal.xy *= MaterialParameters.z;
        normal = ApplyNormalMap(input, geometricNormal, tangentNormal);
    }
    if ((textureFlags & 4u) != 0u)
    {
        const float3 orm = OrmTexture.Sample(MaterialSampler, input.UV).rgb;
        occlusion = orm.r;
        roughness *= orm.g;
        metallic *= orm.b;
    }
#endif

    const uint debugView = LightingOptions.x;
    if (debugView == 2u)
    {
        if (ShadowBiasAndEnabled.w == 0.0f) return float4(0, 0, 0, 1);
        uint width, height;
        ShadowMap.GetDimensions(width, height);
        const uint2 extent = max(uint2(width, height), 1u);
        const uint2 pixel = min(uint2(saturate(input.UV) * extent), extent - 1u);
        const float depth = ShadowMap.Load(int3(pixel, 0));
        return float4(depth, depth, depth, 1.0f);
    }
    if (debugView == 3u)
    {
        return float4(normal * 0.5f + 0.5f, 1.0f);
    }
    if (debugView == 5u)
    {
        const bool selected = (PrimitiveIds.z & 0x100u) != 0u;
        return selected ? float4(1.0f, 0.65f, 0.12f, 1.0f) :
            float4(MaterialBaseColor.rgb * albedo.rgb * 0.2f, 1.0f);
    }

    const float3 lightDirection = LightDirectionAndEnabled.xyz;
    const float shadow = SampleDirectionalShadow(input.WorldPosition, geometricNormal, lightDirection);
    if (debugView == 4u)
    {
        return float4(shadow, shadow, shadow, 1.0f);
    }

    const float3 emissive = max(MaterialEmissive.rgb, 0.0f);
    if (LightDirectionAndEnabled.w == 0.0f && SkyColorAndIntensity.w == 0.0f && debugView == 0u)
    {
        return float4(MaterialBaseColor.rgb * albedo.rgb + emissive, MaterialBaseColor.a * albedo.a);
    }

    const float3 baseColor = debugView == 1u ? float3(0.65f, 0.65f, 0.65f) :
        saturate(MaterialBaseColor.rgb * DecodeSrgb(albedo.rgb));
    metallic = debugView == 1u ? 0.0f : saturate(metallic);
    roughness = debugView == 1u ? 0.5f : clamp(roughness, 0.05f, 1.0f);
    // LocalToWorld maps into the same camera-relative world as ViewProjection.
    const float3 viewDirection = SafeNormalize(CameraWorldPosition.xyz - input.WorldPosition, normal);
    const float3 direct = EvaluateDirectLight(baseColor, metallic, roughness, normal,
        viewDirection, lightDirection) * LightColorAndIntensity.rgb * LightColorAndIntensity.a * shadow;
    const float3 ambient = EvaluateEnvironmentLight(baseColor, metallic, roughness,
        normal, viewDirection, occlusion);
    const float3 radiance = max(direct + ambient + (debugView == 1u ? 0.0f : emissive), 0.0f);
    return float4(EncodeSrgb(radiance / (1.0f + radiance)), MaterialBaseColor.a * albedo.a);
}
