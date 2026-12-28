#include "MeshUniforms.ash"
#include "Skinning.ash"
#include "DiffuseGICommon.ash"
#include "EnvironmentMap.ash"
#include "LocalLights.ash"

#if defined(ANT_STANDARD_SURFACE)
// RequiresExtendedSurface checks these channels before choosing this PSO.
// Keep actual constants in the reflected cbuffer, specializing only reads.
#define MaterialClearcoat float4(0,0,0,0)
#define BoundsRadiusAndPadding float4(0,0,0,0)
#define MaterialTransmission float4(0,1.5,0,0)
#endif

cbuffer ForwardLightUniformData : register(b2)
{
    float4 LightDirectionAndEnabled;
    float4 LightColorAndIntensity;
    row_major float4x4 WorldToShadowClip;
    float4 SkyColorAndIntensity;
    float4 GroundColor;
    float4 ShadowBiasAndEnabled;
    uint4 LightingOptions;
    float4 LocalPositionAndRange[8];
    float4 LocalColorAndIntensity[8];
    float4 LocalDirectionAndOuterCosine[8];
    float4 LocalConeAndType[8];
    float4 DiffuseGIOriginAndSpacing;
    uint4 DiffuseGIGrid;
    uint4 DiffuseGIGridOffset;
    row_major float4x4 WorldToVirtualShadow;
    uint4 VirtualShadowInfo;
    float4 VirtualShadowBias;
    float4 LocalLightBufferOrigin;
    float4 SunShadowParameters;
    float4 ReflectionCenterAndLayer;
    float4 ReflectionExtentAndCount;
    float4 InteriorCenters[4];
    float4 InteriorExtents[4];
    uint4 ReflectionGrid; // XY probe count, Z first half-row, W preset column
};

#if ANT_TEXTURED_BASE_COLOR
Texture2D<float4> AlbedoTexture : register(t0);
Texture2D<float4> NormalTexture : register(t1);
Texture2D<float4> OrmTexture : register(t2);
SamplerState MaterialSampler : register(s0);
#if ANT_VIRTUAL_TEXTURE
Texture2D<float4> VirtualAlbedoAtlas : register(t10);
ByteAddressBuffer VirtualAlbedoTable : register(t11);
Texture2D<float4> VirtualNormalAtlas : register(t12);
ByteAddressBuffer VirtualNormalTable : register(t13);
Texture2D<float4> VirtualOrmAtlas : register(t14);
ByteAddressBuffer VirtualOrmTable : register(t15);
RWByteAddressBuffer VirtualAlbedoFeedback : register(u5);
RWByteAddressBuffer VirtualNormalFeedback : register(u6);
RWByteAddressBuffer VirtualOrmFeedback : register(u7);
#include "VirtualTexture.ash"
#endif
#endif

Texture2D<float> ShadowMap : register(t3);
SamplerComparisonState ShadowSampler : register(s1);
Texture2D<float4> EnvironmentMap : register(t4);
SamplerState EnvironmentSampler : register(s2);
ByteAddressBuffer DiffuseGIProbes : register(t5);
ByteAddressBuffer VirtualShadowPages : register(t6);
Texture2D<float> VirtualShadowDepth : register(t7);
ByteAddressBuffer SceneLocalLights : register(t8);
#include "ScreenOcclusionSampling.ash"
#if defined(ANT_RESOLVE_SURFACE)
static uint4 ResolvedIds;
#define PrimitiveIds ResolvedIds
#define MaterialEmissive float4(0,0,0,-1)
#endif
#include "LocalShadow.ash"
#include "ScreenReflection.ash"

struct VSInput
{
    float3 Position : POSITION;
    float2 UV : TEXCOORD0;
    float3 Normal : NORMAL;
    float4 Tangent : TANGENT;
#if ANT_SKINNED_MESH
    uint4 Joints : BLENDINDICES;
    float4 Weights : BLENDWEIGHT;
#endif
};

struct PSInput
{
    float4 Position : SV_POSITION;
    float2 UV : TEXCOORD0;
    float3 Normal : NORMAL;
    float3 WorldPosition : TEXCOORD1;
    float4 WorldTangent : TANGENT;
};

float3 SafeNormalize(float3 value, float3 fallback)
{
    const float lengthSquared = dot(value, value);
    return lengthSquared > 1e-12f ? value * rsqrt(lengthSquared) : fallback;
}

PSInput TransformSurface(VSInput input, row_major float4x4 objectMatrix, row_major float4x4 normalMatrix)
{
    PSInput output;
    float3 position = input.Position;
    float3 normal = input.Normal;
    float3 tangent = input.Tangent.xyz;
    float3 bitangent = cross(normal, tangent) * input.Tangent.w;
#if ANT_SKINNED_MESH
    position = SkinPosition(position, input.Joints, input.Weights);
    normal = SkinDirection(normal, input.Joints, input.Weights, true);
    tangent = SkinDirection(tangent, input.Joints, input.Weights, false);
    bitangent = SkinDirection(bitangent, input.Joints, input.Weights, false);
#endif
    const float4 worldPosition = BendFoliage(mul(float4(position, 1.0f), objectMatrix), input.UV);
    output.Position = mul(worldPosition, ViewProjection);
    output.WorldPosition = worldPosition.xyz;
    output.UV = input.UV;
    output.Normal = mul(float4(normal, 0.0f), normalMatrix).xyz;
    const float3 worldTangent = mul(float4(tangent, 0.0f), objectMatrix).xyz;
    const float3 worldBitangent = mul(float4(bitangent, 0.0f), objectMatrix).xyz;
    output.WorldTangent = float4(worldTangent, sign(dot(cross(output.Normal, worldTangent), worldBitangent)));
    return output;
}

PSInput VSMain(VSInput input)
{
    return TransformSurface(input, LocalToWorld, NormalToWorld);
}

#if !ANT_SKINNED_MESH
cbuffer InstanceTransforms : register(b3)
{
    row_major float4x4 InstanceWorld[64];
    row_major float4x4 InstanceNormal[64];
};

PSInput VSInstanced(VSInput input, uint instance : SV_InstanceID)
{
    return TransformSurface(input, InstanceWorld[instance], InstanceNormal[instance]);
}
#endif

// GLB tangent frames encode +Y in a normal map, opposite to increasing
// texture V. Use the texture direction for displacing or reading the iris
// chart. Keep normal-map decoding in the original tangent frame.
float3 EyeChartV(float3 normal, float3 tangent, float handedness)
{
    return -cross(normal, tangent) * handedness;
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
    const float3 vertexTangent = input.WorldTangent.xyz - normal * dot(normal, input.WorldTangent.xyz);
    if (abs(input.WorldTangent.w) > 0.5f && dot(vertexTangent, vertexTangent) > 1e-12f)
    {
        const float3 tangent = normalize(vertexTangent);
        return SafeNormalize(tangent * tangentNormal.x +
            cross(normal, tangent) * (input.WorldTangent.w * tangentNormal.y) +
            normal * tangentNormal.z, normal);
    }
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

uint LoadVirtualShadowPage(int2 page)
{
    if (any(page < 0) || any(page >= int2(VirtualShadowInfo.xy)))
        return (VirtualShadowInfo.w & 0x10000u) != 0u ? 0xffffffffu : 0xfffffffeu;
    return VirtualShadowPages.Load((uint(page.y) * VirtualShadowInfo.x + uint(page.x)) * 4u);
}

uint2 VirtualShadowTile(uint entry)
{
    // The CPU packs the physical XY in the low byte. The high bits
    // remain available for the page fade and neighbour coverage.
    return uint2(entry, entry >> 4u) & 15u;
}

float VirtualShadowPageWeight(uint entry)
{
    return entry >= 0xfffffffeu ? 0.0f : float((entry >> 8u) & 255u) / 255.0f;
}

float AdjacentVirtualShadowPageWeight(int2 page, bool ignoreUnrequested)
{
    const uint entry = LoadVirtualShadowPage(page);
    // Guard texels cover a receiver footprint near an unrequested page. A
    // wider disk tap needs the coarse depth where the guard no longer reaches.
    return ignoreUnrequested && entry == 0xfffffffeu ? 1.0f : VirtualShadowPageWeight(entry);
}

float BlendVirtualShadowPageWeight(int2 page, float2 localPosition, float centerWeight, bool ignoreUnrequested)
{
    const float2 edge = saturate(min(localPosition, 1.0f - localPosition) * 8.0f);
    const int2 offset = int2(localPosition.x < 0.5f ? -1 : 1, localPosition.y < 0.5f ? -1 : 1);
    float weight = centerWeight;
    if (edge.x < 1.0f)
        weight = min(weight, lerp(AdjacentVirtualShadowPageWeight(page + int2(offset.x, 0), ignoreUnrequested),
            centerWeight, edge.x));
    if (edge.y < 1.0f)
        weight = min(weight, lerp(AdjacentVirtualShadowPageWeight(page + int2(0, offset.y), ignoreUnrequested),
            centerWeight, edge.y));
    if (all(edge < 1.0f))
        weight = min(weight, lerp(AdjacentVirtualShadowPageWeight(page + offset, ignoreUnrequested),
            centerWeight, max(edge.x, edge.y)));
    return weight;
}

float SampleCoarseDirectionalShadow(float3 biasedPosition, float bias)
{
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

    return ShadowMap.SampleCmpLevelZero(ShadowSampler, shadowUV, ndc.z - bias);
}

float FilterVirtualShadow(float2 pixel, float depth, float2 inverseExtent, float border, float interior,
    float3 screenDx, float3 screenDy)
{
    const float2 atlasScale = float2(interior, -interior);
    const float3 dx = float3(screenDx.xy * atlasScale, screenDx.z);
    const float3 dy = float3(screenDy.xy * atlasScale, screenDy.z);
    // Two-point Gauss quadrature along each screen axis integrates the pixel's
    // oriented footprint. Offsets include the depth change on the receiver.
    const float pixelQuadratureOffset = 0.288675135f; // 1 / (2 * sqrt(3))
    const float2 extent = abs(dx.xy) + abs(dy.xy);
    // Leave half a texel for bilinear comparison at the edge of the guard.
    const float tapScale = min(pixelQuadratureOffset, (border - 0.5f) / max(max(extent.x, extent.y), 1e-5f));
    const float3 sum = (dx + dy) * tapScale;
    const float3 difference = (dx - dy) * tapScale;
    // A very small pixel footprint collapses the four taps to one
    // bilinear lookup. In that limit integrate a [1,2,1] tent centered
    // continuously between texels with the same four comparisons.
    const float footprint = max(extent.x,extent.y);
    const float amount = SunShadowParameters.x>0 ? 1-smoothstep(.35f,1.7f,footprint) : 0;
    const float2 f = frac(pixel-.5f);
    const float2 l = -(1-f)/(3-2*f)-f;
    const float2 r = 1+f/(1+2*f)-f;
    const float2 p = lerp(.5f, (1+2*f)*.25f,amount);
    const float3 ll = lerp(-sum,float3(l,0),amount);
    const float3 rr = lerp(sum,float3(r,0),amount);
    const float3 lr = lerp(-difference,float3(l.x,r.y,0),amount);
    const float3 rl = lerp(difference,float3(r.x,l.y,0),amount);
    return lerp(lerp(
        VirtualShadowDepth.SampleCmpLevelZero(ShadowSampler,(pixel + ll.xy)*inverseExtent,depth + ll.z),
        VirtualShadowDepth.SampleCmpLevelZero(ShadowSampler,(pixel + rl.xy)*inverseExtent,depth + rl.z),p.x),
        lerp(VirtualShadowDepth.SampleCmpLevelZero(ShadowSampler,(pixel + lr.xy)*inverseExtent,depth + lr.z),
             VirtualShadowDepth.SampleCmpLevelZero(ShadowSampler,(pixel + rr.xy)*inverseExtent,depth + rr.z),p.x),p.y);
}

#include "SunSoftShadow.ash"

float SampleDirectionalShadow(float3 position, float3 geometricNormal, float3 lightDirection, bool receivesSun)
{
    if (ShadowBiasAndEnabled.w == 0.0f)
        return 1.0f;

    const float3 biasedPosition = position + geometricNormal * ShadowBiasAndEnabled.z;
    const float slope = 1.0f - saturate(dot(geometricNormal, lightDirection));
    const float bias = ShadowBiasAndEnabled.x + slope * ShadowBiasAndEnabled.y;
    const bool hasCoarse = (LightingOptions.w & 4u) != 0u;
    float hard = 1.0f;
    float3 virtualPosition = 0.0f;
    float2 inverseExtent = 0.0f;
    float fineBias = 0.0f;
    float weight = 0.0f;
    uint entry = 0xffffffffu;
    if (VirtualShadowInfo.z != 0u)
    {
        virtualPosition = mul(float4(biasedPosition, 1.0f), WorldToVirtualShadow).xyz;
        // Fine derivatives must be evaluated before the page-dependent branches.
        const float3 screenDx = ddx_fine(virtualPosition);
        const float3 screenDy = ddy_fine(virtualPosition);
        // Derivatives need the whole quad. Once evaluated, a receiver with no
        // sun-facing base or coat lobe has exactly zero direct sun contribution.
        if (!receivesSun)
            return 1.0f;
        const float viewDepth = VirtualShadowBias.z > 0.0f ? mul(float4(position, 1.0f), View).z : 0.0f;
        if (viewDepth <= VirtualShadowBias.z && all(virtualPosition.xy >= 0.0f) &&
            all(virtualPosition.xy < float2(VirtualShadowInfo.xy)) &&
            virtualPosition.z >= 0.0f && virtualPosition.z <= 1.0f)
        {
            const int2 page = int2(virtualPosition.xy);
            entry = LoadVirtualShadowPage(page);
            weight = VirtualShadowPageWeight(entry);
            const float2 pointInPage = frac(virtualPosition.xy);
            if (weight > 0.0f && hasCoarse && VirtualShadowBias.w > 0.0f)
            {
                // Tie the weight at a page edge to both adjoining pages. Guard
                // texels keep the fine PCF result continuous beneath this blend.
                if ((entry & 0x10000u) == 0u)
                    weight = BlendVirtualShadowPageWeight(page, pointInPage, weight, true);
                if (VirtualShadowBias.z > 0.0f)
                    weight *= saturate((VirtualShadowBias.z - viewDepth) / VirtualShadowBias.w);
            }
            if (weight > 0.0f)
            {
                const uint2 slot = VirtualShadowTile(entry);
                const float border = 2.0f;
                const uint tilePixels = VirtualShadowInfo.w & 0xffffu;
                const float interior = float(tilePixels) - 2.0f * border;
                const float2 pixel = float2(slot * tilePixels) + border +
                    float2(pointInPage.x, 1.0f - pointInPage.y) * interior;
                uint width, height;
                VirtualShadowDepth.GetDimensions(width, height);
                fineBias = VirtualShadowBias.x + slope * VirtualShadowBias.y;
                inverseExtent = rcp(float2(width, height));
                const float fine = FilterVirtualShadow(pixel, virtualPosition.z - fineBias,
                    inverseExtent, border, interior, screenDx, screenDy);
                hard = weight >= 1.0f || !hasCoarse ? fine :
                    lerp(SampleCoarseDirectionalShadow(biasedPosition, bias), fine, weight);
            }
        }
    }
    if (weight <= 0.0f && (hasCoarse || VirtualShadowInfo.z == 0u))
        hard = SampleCoarseDirectionalShadow(biasedPosition, bias);
    if (SunShadowParameters.x <= 0.0f)
        return hard;
    return SampleSoftSunShadow(biasedPosition, geometricNormal, bias, hasCoarse, virtualPosition,
        fineBias, weight, entry, inverseExtent, hard);
}

float ProbeVisibility(uint address, float3 direction, float distance, float spacing)
{
    const float2 at = DiffuseGIDirectionUV(direction) * 4.0f - .5f;
    const int2 start = int2(floor(at));
    const float2 t = frac(at);
    // The shading cache includes both folded seams and all four corners.
    const uint first = address + 96u + 4u * uint((start.y+1)*6 + start.x+1);
    const uint4 packed = uint4(DiffuseGIProbes.Load2(first), DiffuseGIProbes.Load2(first+24u));
    // Interpolate visibility, not depth. Mixing a close wall and far sky
    // before the comparison would invent a gap between them.
    const float4 excess = max(0.0f,distance / spacing - f16tof32(packed & 65535u));
    const float4 normalized = excess * f16tof32(packed >> 16u);
    const float4 probability = rcp(1.0f + normalized * normalized);
    const float4 v = probability * probability * probability;
    return lerp(lerp(v.x,v.y,t.x), lerp(v.z,v.w,t.x), t.y);
}

// The same partition is used for reflected and transmitted diffuse light
// from the sun, local emitters, probe volume and distant environment.
// Cutout hair with a dedicated shading profile must not opt into this path.
float LeafTransmission()
{
    return MaterialEmissive.w >= 0 && BoundsRadiusAndPadding.w <= 0 &&
        (LightingOptions.x == 0u || LightingOptions.x == 6u) ? clamp(.92f * MaterialClearcoat.z, 0, .48f) : 0.0f;
}

float4 ReadProbeLobes(uint address, uint3 lobes, float3 weights)
{
    const float4 x = asfloat(DiffuseGIProbes.Load4(address + lobes.x * 16u));
    const float4 y = asfloat(DiffuseGIProbes.Load4(address + lobes.y * 16u));
    const float4 z = asfloat(DiffuseGIProbes.Load4(address + lobes.z * 16u));
    return x * weights.x + y * weights.y + z * weights.z;
}

float3 EvaluateDiffuseGI(float3 position, float3 geometricNormal, float3 normal, bool evaluateSky, out float skyVisibility)
{
    skyVisibility = 1.0f;
    const float spacing = DiffuseGIOriginAndSpacing.w;
    if (spacing <= 0.0f)
        return 0.0f;
    const float3 gridPosition = (position - DiffuseGIOriginAndSpacing.xyz) / spacing;
    if (any(gridPosition < -1.0f) || any(gridPosition > float3(DiffuseGIGrid.xyz)))
        return 0.0f;
    const int3 corner = clamp(int3(floor(gridPosition)), 0, int3(DiffuseGIGrid.xyz) - 2);
    const float3 delta = saturate(gridPosition - float3(corner));
    // Each axis of the two neighbouring cells can cross the scroll seam only once.
    // Precompute their linear-index terms for all eight probes of this pixel.
    const uint3 size = DiffuseGIGrid.xyz;
    const uint3 shifted = uint3(corner) + DiffuseGIGridOffset.xyz;
    const uint3 low = shifted - uint3(shifted >= size) * size;
    const uint3 next = low + 1u;
    const uint3 high = next - uint3(next >= size) * size;
    const uint3 stride = uint3(1u, size.x, size.x * size.y);
    const uint3 lowTerm = low * stride, highTerm = high * stride;
    const float transmission = LeafTransmission();
    const float3 biasedPosition = position + geometricNormal * ((1.0f - 2 * transmission) * .12f * spacing);
    const float3 absoluteNormal = abs(normal);
    const float projection = max(dot(absoluteNormal, float3(1, 1, 1)), 1e-6f);
    const float3 weights = absoluteNormal / projection;
    float3 result = 0.0f;
    float totalWeight = 0.0f;
    float skyOcclusion = 0.0f, spatialSupport = 0.0f, radianceSupport = 0.0f;
    float rejectedSkyWeight = 0.0f;
    const uint3 lobes = uint3(normal.x < 0.0f ? 1u : 0u, normal.y < 0.0f ? 3u : 2u, normal.z < 0.0f ? 5u : 4u);
    [loop]
    for (uint i = 0u; i < 8u; ++i)
    {
        const uint3 stepToProbe = uint3(i & 1u, (i >> 1u) & 1u, (i >> 2u) & 1u);
        const uint3 probeCell = uint3(corner) + stepToProbe;
        const uint slot = ((i & 1u) ? highTerm.x : lowTerm.x) + ((i & 2u) ? highTerm.y : lowTerm.y) +
            ((i & 4u) ? highTerm.z : lowTerm.z);
        const uint address = slot * DiffuseGIGrid.w;
        const float3 probe = DiffuseGIOriginAndSpacing.xyz + float3(probeCell) * spacing;
        const float3 offset = biasedPosition - probe;
        const float distanceSquared = dot(offset, offset);
        const float inverseDistance = rsqrt(max(distanceSquared, 1e-12f));
        const float distance = distanceSquared * inverseDistance;
        const float3 toSurface = distanceSquared > 1e-12f ? offset * inverseDistance : -geometricNormal;
        const float3 trilinear = lerp(1.0f - delta, delta, float3(stepToProbe));
        const float facing = dot(-toSurface, geometricNormal);
        const float locationWeight = trilinear.x * trilinear.y * trilinear.z *
            max(0.02f, lerp(saturate(facing), saturate(-facing), transmission));
        spatialSupport += locationWeight;
        if (locationWeight <= 0.0f) continue;
        const float3 record = asfloat(DiffuseGIProbes.Load3(address + 240u));
        const float validity = record.x;
        const float radianceCoverage = record.y;
        const float skyCoverage = record.z;
        const bool gatherSky = evaluateSky && skyCoverage > 0.0f;
        const bool gatherRadiance = radianceCoverage > 0.0f;
        if (!gatherRadiance && !gatherSky)
            continue;
        const float weight = locationWeight * ProbeVisibility(address, toSurface, distance, spacing) * validity;
        float4 directional = ReadProbeLobes(address, lobes, weights);
        [branch] if (transmission > 0.0f)
        {
            // Opposite lobes occupy adjacent slots. Do not perform a second
            // spatial gather, or count the visibility and coverage twice.
            const float4 reverse = ReadProbeLobes(address, lobes ^ 1u, weights);
            directional = lerp(directional, reverse * float4(.93f, 1, .56f, 1), transmission);
        }
        if (gatherRadiance)
        {
            const float radianceWeight = weight * radianceCoverage;
            result += radianceWeight * directional.rgb;
            totalWeight += radianceWeight;
            radianceSupport += locationWeight * radianceCoverage;
        }
        if (gatherSky)
        {
            skyOcclusion += weight * skyCoverage * saturate(1.0f - directional.w);
            rejectedSkyWeight += (locationWeight - weight) * skyCoverage;
        }
    }
    // A probe rejected by wall visibility carries no evidence of an open sky.
    // Remove only its *published* share. Keep cold history neutral and fade
    // out isolated grazing samples rather than dividing by a vanishing weight.
    const float skySupport = max(max(spatialSupport - rejectedSkyWeight, .24f * spatialSupport), .03f);
    skyVisibility = saturate(1.0f - skyOcclusion / skySupport);
    // With every surrounding probe occluded, let the irradiance decay instead of
    // amplifying the remaining low-probability samples back to full strength.
    // Normalizing just the ready samples can give the first published probe
    // full brightness. Apply independently faded geometric neighbourhood coverage.
    const float readyCoverage = smoothstep(0.0f, 1.0f, radianceSupport / max(spatialSupport, 1e-8f));
    return result * (readyCoverage / max(totalWeight, 0.03f));
}

float3 ComputeF0(float3 baseColor, float metallic)
{
    return lerp(float3(0.04f, 0.04f, 0.04f), baseColor, metallic);
}

float3 ComputeDielectricFresnel(float4 specular, float schlickWeight)
{
    const float3 f0 = saturate(0.04f * specular.rgb) * specular.w;
    return lerp(f0, specular.w.xxx, schlickWeight);
}

float MaxChannel(float3 color)
{
    return max(color.r, max(color.g, color.b));
}

// The last two material scalars opt in to a diffuse terminator wrap and
// grazing fibre response. Keep the specular normal and its cosine unchanged.
float3 DiffuseIncident(float3 diffuse, float cosine, float nDotV)
{
    // Pixel permutations are shared by rigid and skinned draws. Select the
    // profile from the material; ANT_SKINNED_MESH is a vertex-only switch.
    const float nDotL = saturate(cosine);
    [branch] if (LightingOptions.x != 0u || !any(MaterialClearcoat.zw > 0))
        return diffuse * nDotL;
    [branch] if (MaterialEmissive.w >= 0 && MaterialClearcoat.z > 0 && BoundsRadiusAndPadding.w <= 0)
    {
        // Thin leaves pass some light through the reverse side. Divide the
        // available energy between the two hemispheres and absorb more blue.
        const float transmittance = LeafTransmission();
        const float reflected = saturate((cosine+.19f)/1.19f)/1.19f;
        const float transmitted = saturate((.27f-cosine)/1.27f)/1.27f;
        return diffuse * ((1-transmittance)*reflected +
            transmittance*transmitted*float3(.93f,1.f,.56f));
    }
    const float3 spread = MaterialClearcoat.z * float3(1.0f, .51f, .31f);
    const float3 wrapped = saturate((cosine + spread) / (1.0f + spread)) / (1.0f + spread);
    [branch] if (BoundsRadiusAndPadding.w>0 && MaterialClearcoat.z>0 && MaterialClearcoat.w<=0)
    {
        // Normalize a smooth diffuse horizon over both hemispheres. Channel
        // separation is deliberately small here: the screen-space pass already
        // models the longer transport distance of red light in tissue.
        float3 s = max(.001f, MaterialClearcoat.z) * float3(1.29f,1.16f,1.09f);
        float3 r = sqrt(cosine*cosine+s*s);
        float3 normalization = sqrt(1+s*s)+s*s*log((1+sqrt(1+s*s))/s);
        float3 profile = .5f*(cosine+r)/normalization;
        // Blend from the existing wrap response, including its normalization.
        // An infinitesimal profile must not jump back to Lambert shading.
        return diffuse * lerp(wrapped,profile,saturate(BoundsRadiusAndPadding.w));
    }
    const float rim = 1.0f - nDotV;
    const float sheen = MaterialClearcoat.w * rim * rim * rim * nDotL;
    return diffuse * wrapped + sheen * (.19f * sqrt(saturate(diffuse)));
}

float3 EvaluateDirectLight(
    float3 baseColor, float metallic, float roughness, float3 normal, float3 viewDirection,
    float3 lightDirection, float4 specular, float3 strand = 0.0f)
{
    const float nDotL = saturate(dot(normal, lightDirection));
    const float nDotV = max(saturate(dot(normal, viewDirection)), 1e-4f);
    const float3 halfDirection = SafeNormalize(viewDirection + lightDirection, normal);
    const float nDotH = saturate(dot(normal, halfDirection));
    const float vDotH = saturate(dot(viewDirection, halfDirection));
    const float alpha2 = roughness * roughness * roughness * roughness;
    const float denominator = nDotH * nDotH * (alpha2 - 1.0f) + 1.0f;
    const float pi = 3.14159265f;

    float distribution = alpha2 / max(pi * denominator * denominator, 1e-6f);
    [branch] if (BoundsRadiusAndPadding.y > 0 && dot(strand,strand) > .5f)
    {
        // Elliptical GGX. Preserve the product of the two slope widths, narrowing
        // the longitudinal lobe while allowing a broader azimuthal reflection.
        const float ratio2 = max(.13f,1-.87f*BoundsRadiusAndPadding.y);
        const float ht = dot(strand,halfDirection);
        const float across = dot(cross(normal,strand),halfDirection);
        const float ellipse = ht*ht/ratio2 + across*across*ratio2 + nDotH*nDotH*alpha2;
        distribution = alpha2 / max(pi*ellipse*ellipse,1e-6f);
        // Two displaced longitudinal lobes. Keep the broad internal reflection
        // tinted by the fibre and the primary cuticle response near neutral.
        [branch] if (BoundsRadiusAndPadding.w > 0)
        {
            // Rougher fibres spread the cuticle orientations. Decouple the
            // broad secondary return from the narrow primary highlight.
            float shift = (.046f+.143f*(roughness-.35f))*nDotH;
            float width2 = max(.0036f,alpha2*ratio2);
            float along = ht + shift;
            float opposed = ht - 1.75f*shift;
            float lobe = exp2(-1.442695f*along*along/width2);
            float inner = exp2(-.505f*opposed*opposed/width2);
            float azimuth = saturate(.25f+.75f*nDotH);
            float grazing = pow(1-saturate(dot(viewDirection,halfDirection)),5);
            float3 tint = sqrt(saturate(baseColor));
            // A longitudinal lobe alone also lights the back of the card.
            // Modulate the cuticle return by projected light incidence;
            // the internal reflection and transmission keep the shaft tint.
            float3 cuticle = (.62f+.38f*tint)*(.43f+.57f*nDotL);
            float3 sheen = (.026f*specular.w+.115f*grazing)*azimuth*
                (.61f*lobe*cuticle + .39f*inner*tint)*rsqrt(width2)*.56419f;
            float projected = sqrt(saturate(1-dot(strand,lightDirection)*dot(strand,lightDirection)));
            float3 transmitted = tint*baseColor*.19f*saturate(-dot(normal,lightDirection))*projected;
            float3 fibre = baseColor*(.63f*nDotL+.17f*projected)/pi + transmitted + sheen*projected;
            float3 standard = DiffuseIncident(baseColor/pi, dot(normal,lightDirection),nDotV)
                            + .04f*specular.w*distribution*.25f*nDotL/max(.18f,nDotV);
            return lerp(standard,fibre,saturate(BoundsRadiusAndPadding.w));
        }
    }
    // Blend two normalized GGX distributions at the skin pore scale. The
    // sharper lobe is footprint limited; broad tissue keeps its own roughness.
    [branch] if (BoundsRadiusAndPadding.w>0 && MaterialClearcoat.z>0 && MaterialClearcoat.w<=0)
    {
        float narrow = max(.21f,roughness*.62f);
        float narrow2 = narrow*narrow*narrow*narrow;
        float denom = nDotH*nDotH*(narrow2-1)+1;
        distribution = lerp(distribution,narrow2/max(pi*denom*denom,1e-6f),
                            .204f*BoundsRadiusAndPadding.w);
    }
    const float k = (roughness + 1.0f) * (roughness + 1.0f) / 8.0f;
    const float visibility = 0.25f / ((nDotL * (1.0f - k) + k) * (nDotV * (1.0f - k) + k));
    const float schlickWeight = pow(1.0f - vDotH, 5.0f);
    if (any(specular != 1.0f))
    {
        const float3 dielectricFresnel = ComputeDielectricFresnel(specular, schlickWeight);
        const float3 metalFresnel = lerp(baseColor, 1.0f, schlickWeight);
        const float3 fresnel = lerp(dielectricFresnel, metalFresnel, metallic);
        const float3 diffuse = (1.0f - MaxChannel(dielectricFresnel)) * (1.0f - metallic) * baseColor / pi;
        return DiffuseIncident(diffuse, dot(normal, lightDirection), nDotV) + distribution * visibility * fresnel * nDotL;
    }
    const float3 f0 = ComputeF0(baseColor, metallic);
    const float3 fresnel = f0 + (1.0f - f0) * schlickWeight;
    const float3 diffuse = (1.0f - fresnel) * (1.0f - metallic) * baseColor / pi;
    return DiffuseIncident(diffuse, dot(normal, lightDirection), nDotV) + distribution * visibility * fresnel * nDotL;
}

struct ClearcoatLayer
{
    float3 Normal;
    float3 Strand;
    float Roughness;
    float LayerWeight;
    float NdotV;
};

ClearcoatLayer BuildClearcoat(float2 surface, float3 geometricNormal, float3 viewDirection)
{
    ClearcoatLayer coat = (ClearcoatLayer)0;
    [branch]
    if (surface.x > 0.0f)
    {
        // This constant clear layer uses the geometric normal. The base
        // material can independently deflect its lobe with a normal texture.
        coat.Normal = geometricNormal;
        coat.Roughness = clamp(surface.y, 0.05f, 1.0f);
        coat.NdotV = max(saturate(dot(coat.Normal, viewDirection)), 1e-4f);
        const float grazing = 1.0f - coat.NdotV;
        const float grazing2 = grazing * grazing;
        const float fresnel = 0.04f + 0.96f * grazing2 * grazing2 * grazing;
        coat.LayerWeight = saturate(surface.x) * fresnel;
    }
    return coat;
}

float3 EvaluateLayeredDirectLight(float3 baseColor, float metallic, float roughness, float3 normal, float3 viewDirection,
    float3 lightDirection, float4 specular, ClearcoatLayer coat)
{
    float3 result = EvaluateDirectLight(baseColor, metallic, roughness, normal, viewDirection, lightDirection, specular, coat.Strand);
    [branch]
    if (coat.LayerWeight > 0.0f)
    {
        const float3 halfDirection = SafeNormalize(viewDirection + lightDirection, coat.Normal);
        const float nDotL = saturate(dot(coat.Normal, lightDirection));
        const float nDotH = saturate(dot(coat.Normal, halfDirection));
        const float roughness2 = coat.Roughness * coat.Roughness;
        const float alpha2 = roughness2 * roughness2;
        const float denominator = (1.0f - nDotH * nDotH) + nDotH * nDotH * alpha2;
        const float distribution = alpha2 / (3.14159265f * denominator * denominator);
        const float geometryBias = (coat.Roughness + 1.0f) * (coat.Roughness + 1.0f) / 8.0f;
        const float visibility = 0.25f / ((nDotL * (1.0f - geometryBias) + geometryBias) *
            (coat.NdotV * (1.0f - geometryBias) + geometryBias));
        result = lerp(result, (distribution * visibility * nDotL).xxx, coat.LayerWeight);
    }
    return result;
}

bool UsesHdrEnvironmentMap()
{
    return (LightingOptions.w & 8u) != 0u;
}

float RoughEnvironmentMip(float lastMip, float roughness)
{
    // Authored HDR reserves the terminal level for cosine-weighted diffuse radiance.
    const float lastRoughMip = UsesHdrEnvironmentMap() ? max(lastMip - 1.0f, 0.0f) : lastMip;
    return lastRoughMip * roughness * roughness;
}

float2 PanelUV(float2 uv, float lod, float panel)
{
    uint width, height;
    EnvironmentMap.GetDimensions(width, height);
    // Trilinear reads must stay inside the panel at the coarser of both mips.
    const float rows = ReflectionExtentAndCount.w;
    const float edge = min(.5f, .5f * exp2(ceil(lod)) * rows / height);
    return float2(uv.x, (panel + clamp(uv.y, edge, 1.0f-edge)) / rows);
}

float3 SampleEnvironmentRadiance(float3 direction, float lod)
{
    const bool hdr = UsesHdrEnvironmentMap();
    float2 uv = EnvironmentMapUv(direction, hdr ? GroundColor.w : 0.0f);
    if (ReflectionExtentAndCount.w > 1.0f) uv = PanelUV(uv, lod, 0);
    const float3 radiance = EnvironmentMap.SampleLevel(EnvironmentSampler, uv, lod).rgb;
    return hdr ? max(radiance, 0.0f) * SkyColorAndIntensity.rgb : radiance;
}

// A local capture covers a 2:1 rectangle in a half-width tile. Pin the
// vertical and horizontal bilinear footprints to this tile at both mips.
float3 SampleReflectionTile(float3 hit, float2 tile, float lod)
{
    uint width, height;
    EnvironmentMap.GetDimensions(width, height);
    const float rows = ReflectionExtentAndCount.w;
    const float2 pad = min(.5f, exp2(ceil(lod)) * float2(1.0f/width, rows/height));
    const float2 uv = clamp(EnvironmentMapUv(SafeNormalize(hit, float3(0,0,1)), 0), pad, 1.0f-pad);
    const float2 sampleUV = (tile+uv)*float2(.5f,.5f/rows);
    return max(EnvironmentMap.SampleLevel(EnvironmentSampler,sampleUV,lod).rgb, 0.0f);
}

float3 ExteriorProbe(float3 hit, uint2 cell, float3 extent, float2 pitch, float lod)
{
    const float3 capture = float3((float2(cell)+.5f)*pitch-extent.xy, 0);
    const uint row = ReflectionGrid.z + cell.y*ReflectionGrid.x + cell.x;
    return SampleReflectionTile(hit-capture, float2(ReflectionGrid.w, row), lod);
}

float3 ExteriorGridRadiance(float3 p, float3 hit, float3 extent, float lod)
{
    // Intersect the room only once. Each capture is reprojected to that same
    // world-space point before interpolation, including during camera motion.
    const float2 pitch = 2.0f*extent.xy/float2(ReflectionGrid.xy);
    const float2 cell = clamp((p.xy+extent.xy)/pitch-.5f, 0, float2(ReflectionGrid.xy)-1);
    const uint2 lo = uint2(cell);
    const uint2 hi = min(lo+1u, ReflectionGrid.xy-1u);
    const float2 f = smoothstep(0, 1, frac(cell));
    float3 a = ExteriorProbe(hit, lo, extent, pitch, lod);
    [branch] if (hi.x != lo.x)
        a = lerp(a, ExteriorProbe(hit, uint2(hi.x,lo.y), extent, pitch, lod), f.x);
    [branch] if (hi.y == lo.y) return a;
    float3 b = ExteriorProbe(hit, uint2(lo.x,hi.y), extent, pitch, lod);
    [branch] if (hi.x != lo.x)
        b = lerp(b, ExteriorProbe(hit, hi, extent, pitch, lod), f.x);
    return lerp(a, b, f.y);
}

float3 ReflectedRadiance(float3 position, float3 direction, float lod, float roughness, float visibility = 1.0f)
{
    // Visibility only attenuates the distant sky. Room captures and screen
    // hits already record irradiance on this side of the occluder.
    const float3 sky = SampleEnvironmentRadiance(direction,lod) * visibility;
    float3 fallback = sky;
    [branch] if (ReflectionCenterAndLayer.w > 0 && roughness < .65f)
    {
        const float3 p = position - ReflectionCenterAndLayer.xyz;
        const float3 extent = ReflectionExtentAndCount.xyz;
        const float3 fraction = abs(p) / max(extent, .0001f);
        const float blend = (1-smoothstep(.72f,1.0f,max(max(fraction.x,fraction.y),fraction.z))) *
                            (1-smoothstep(.4f,.65f,roughness));
        [branch] if (blend > 0)
        {
            const float3 toward = lerp(-1.0f, 1.0f, step(0.0f, direction));
            const float3 distance = (extent - toward * p) / max(abs(direction), .000001f);
            const float3 hit = p + direction * min(min(distance.x,distance.y),distance.z);
            // Local captures already contain the preset's illumination.
            float3 local;
            [branch] if (ReflectionGrid.x != 0u)
                local = ExteriorGridRadiance(p, hit, extent, lod);
            else
            {
                const float2 uv = PanelUV(EnvironmentMapUv(normalize(hit),0),lod,ReflectionCenterAndLayer.w);
                local = max(EnvironmentMap.SampleLevel(EnvironmentSampler,uv,lod).rgb,0.0f);
            }
            fallback = lerp(fallback, local / max(.001f,SkyColorAndIntensity.w), blend);
        }
        // The first pair covers rooms, the second pair refines smaller zones.
        // Overlapping detail probes share a normalized weight within their tier.
        float3 detailLight = 0;
        float detailWeight = 0;
        [unroll] for (uint i = 0; i < 4; ++i)
        {
            const float4 room = InteriorExtents[i];
            const float3 relative = position - InteriorCenters[i].xyz;
            const float3 relativeSize = abs(relative) / max(room.xyz, .0001f);
            const float reach = max(relativeSize.x,max(relativeSize.y,relativeSize.z));
            [branch] if (room.w > 0 && reach < 1)
            {
                const float3 toward = lerp(-1.0f, 1.0f, step(0.0f, direction));
                const float3 distance = (room.xyz - toward * relative) / max(abs(direction), .000001f);
                const float3 hit = relative + direction * min(min(distance.x,distance.y),distance.z);
                const float3 roomLight = SampleReflectionTile(hit, float2(InteriorCenters[i].w, room.w), lod);
                const float fade = (1-smoothstep(i < 2 ? .85f : .43f,1.0f,reach)) *
                                   (1-smoothstep(.48f,.65f,roughness));
                const float3 normalized = roomLight / max(.001f,SkyColorAndIntensity.w);
                if (i < 2) fallback = lerp(fallback, normalized, fade);
                else
                {
                    detailLight += normalized * fade;
                    detailWeight += fade;
                }
            }
        }
        fallback = lerp(fallback, detailLight / max(.0001f,detailWeight), saturate(detailWeight));
    }
    return ResolveScreenReflection(position, direction, roughness, fallback);
}

float3 EvaluateEnvironmentLight(float3 baseColor, float metallic, float roughness, float3 normal,
    float3 viewDirection, float occlusion, float4 specular, float skyVisibility, float3 position, float3 faceNormal)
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
    float3 diffuseRadiance = lerp(GroundColor.rgb, SkyColorAndIntensity.rgb, normalSkyWeight);
    float3 specularRadiance = lerp(GroundColor.rgb, SkyColorAndIntensity.rgb, filteredSkyWeight);
    const float reflectedVisibility = lerp(1.0f, saturate(.09f + .91f * skyVisibility),
        lerp(.45f, 1.0f, roughness));
    const float transmission = LeafTransmission();
    float3 reverseDiffuse = lerp(GroundColor.rgb, SkyColorAndIntensity.rgb, 1.0f - normalSkyWeight);
    if ((LightingOptions.w & 2u) != 0u)
    {
        uint width, height, mips;
        EnvironmentMap.GetDimensions(0u, width, height, mips);
        const float lastMip = float(max(mips, 1u) - 1u);
        const float diffuseMip = UsesHdrEnvironmentMap() ? lastMip : lastMip * 0.8f;
        diffuseRadiance = SampleEnvironmentRadiance(normal, diffuseMip);
        [branch] if (transmission > 0)
            reverseDiffuse = SampleEnvironmentRadiance(-normal, diffuseMip);
        specularRadiance = ReflectedRadiance(position, reflection, RoughEnvironmentMip(lastMip, roughness),
            roughness, reflectedVisibility);
    }
    else specularRadiance *= reflectedVisibility;
    diffuseRadiance = lerp(diffuseRadiance, reverseDiffuse * float3(.93f, 1, .56f), transmission);
    diffuseRadiance *= skyVisibility;

    // A strong normal map can turn a reflection ray below the actual
    // substrate. Fade that unsupported lobe without darkening the diffuse.
    const float faceView = dot(faceNormal,viewDirection);
    const float horizon = saturate(1.0f+dot(reflection,faceNormal));
    // Back-facing and edge-on shading has no valid outward hemisphere
    // for this approximation. Preserve its two-sided environment response.
    specularRadiance *= lerp(1.0f,horizon*horizon,smoothstep(0,.08f,faceView));
    const float3 f0 = ComputeF0(baseColor, metallic);
    const float nDotV = saturate(dot(normal, viewDirection));
    const float schlickWeight = pow(1.0f - nDotV, 5.0f);
    if (any(specular != 1.0f))
    {
        const float3 dielectricFresnel = ComputeDielectricFresnel(specular, schlickWeight);
        const float3 metalFresnel = lerp(baseColor, max(baseColor, 1.0f - roughness), schlickWeight);
        const float3 fresnel = lerp(dielectricFresnel, metalFresnel, metallic);
        const float diffuseWeight = (1.0f - MaxChannel(dielectricFresnel)) * (1.0f - metallic);
        return (diffuseRadiance * baseColor * diffuseWeight + specularRadiance * fresnel) *
            (SkyColorAndIntensity.w * occlusion);
    }
    const float3 fresnel = lerp(f0, max(f0, 1.0f - roughness), schlickWeight);
    const float3 diffuseWeight = (1.0f - fresnel) * (1.0f - metallic);
    return (diffuseRadiance * baseColor * diffuseWeight + specularRadiance * fresnel) *
        (SkyColorAndIntensity.w * occlusion);
}

float3 EvaluateLayeredEnvironment(float3 position, float3 baseColor, float metallic, float roughness, float3 normal,
    float3 viewDirection, float occlusion, float4 specular, float skyVisibility, ClearcoatLayer coat, float3 faceNormal)
{
    float3 result = EvaluateEnvironmentLight(baseColor, metallic, roughness, normal, viewDirection, occlusion, specular, skyVisibility, position, faceNormal);
    [branch]
    if (coat.LayerWeight > 0.0f && SkyColorAndIntensity.w > 0.0f)
    {
        const float3 reflection = reflect(-viewDirection, coat.Normal);
        const float reflectedSky = saturate(reflection.z * 0.5f + 0.5f);
        const float skyWeight = lerp(reflectedSky, 0.5f, coat.Roughness * coat.Roughness);
        float3 reflectedRadiance = lerp(GroundColor.rgb, SkyColorAndIntensity.rgb, skyWeight);
        if ((LightingOptions.w & 2u) != 0u)
        {
            uint width, height, mips;
            EnvironmentMap.GetDimensions(0u, width, height, mips);
            reflectedRadiance = ReflectedRadiance(position,reflection, RoughEnvironmentMip(float(max(mips, 1u) - 1u), coat.Roughness),
                coat.Roughness, lerp(.55f, 1.0f, skyVisibility));
        }
        result = lerp(result, reflectedRadiance * (SkyColorAndIntensity.w * occlusion), coat.LayerWeight);
    }
    return result;
}

uint4 LoadLocalLightMask(uint cell)
{
    const uint words = (LightingOptions.z + 31u) >> 5;
    const uint address = LightingOptions.z * 64u + cell * (4u * words);
    [branch] if (words == 1u) return uint4(SceneLocalLights.Load(address),0u,0u,0u);
    [branch] if (words == 2u) return uint4(SceneLocalLights.Load2(address),0u,0u);
    [branch] if (words == 3u) return uint4(SceneLocalLights.Load3(address),0u);
    return SceneLocalLights.Load4(address);
}

uint4 SceneLocalLightMask(float3 receiver)
{
    // Same padding as BuildLocalLightGrid, applied at both cell boundaries.
    const float4 horizontal = LocalPositionAndRange[0];
    const float4 depth = LocalPositionAndRange[1];
    const float cellPad = 1.0f / 1024.0f;
    const float3 coordinate = (receiver - float3(horizontal.xy, depth.x)) * float3(horizontal.zw, depth.y);
    const uint dimension = uint(depth.z);
    const bool useHeight = depth.w > 0;
    if (any(coordinate.xy < -cellPad) || any(coordinate.xy > depth.z + cellPad) ||
        (useHeight && (coordinate.z < -cellPad || coordinate.z > depth.z + cellPad))) return 0u;
    const uint3 cell = uint3(clamp(coordinate, 0.0f, depth.z-1));
    uint4 mask = LoadLocalLightMask(cell.y * dimension + cell.x);
    [branch] if (useHeight)
        mask &= LoadLocalLightMask(dimension * dimension + cell.z);
    return mask;
}

float3 EvaluateLocalLights(float3 position, float3 baseColor, float metallic, float roughness,
                           float3 normal, float3 viewDirection, float4 specular, ClearcoatLayer coat, float3 geometricNormal)
{
    float3 direct = 0;
    const bool buffered = (LightingOptions.w & 32u) != 0u;
    const float3 receiver = buffered ? position - LocalLightBufferOrigin.xyz : position;
    const bool useGrid = (LightingOptions.w & 64u) != 0u;
    uint4 mask = 0u;
    [branch]
    if (useGrid)
        mask = SceneLocalLightMask(receiver);
    const uint lightCount = useGrid ? countbits(mask.x) + countbits(mask.y) + countbits(mask.z) + countbits(mask.w) :
        (buffered ? LightingOptions.z : min(LightingOptions.z, 8u));
    uint first = 0u;
    [loop]
    for (uint next = 0; next < lightCount; ++next)
    {
        // Enumerate every overlapping light in original scene order to retain the same accumulation.
        uint i = next;
        [branch] if (useGrid)
        {
            // Advance only after consuming a complete plane. A cell may have
            // no candidates in one or more intermediate planes.
            if (mask.x == 0u)
            {
                if (mask.y != 0u)      { mask = uint4(mask.yzw, 0u); first += 32u; }
                else if (mask.z != 0u) { mask = uint4(mask.zw, 0u, 0u); first += 64u; }
                else                   { mask = uint4(mask.w, 0u, 0u, 0u); first += 96u; }
            }
            i = first + firstbitlow(mask.x);
            mask.x &= mask.x - 1u;
        }
        const uint inlineIndex = min(i, 7u);
        const float4 source = buffered ? LoadLocalLightPositionAndRange(SceneLocalLights, i) : LocalPositionAndRange[inlineIndex];
        const float3 offset = source.xyz - receiver;
        const float3 normalizedOffset = offset / source.w;
        const float rangeFade = 1.0f - dot(normalizedOffset, normalizedOffset);
        if (!(rangeFade > 0.0f))
            continue;
        PackedLocalLight light;
        [branch]
        if (buffered)
            light = LoadLocalLight(SceneLocalLights, i, source);
        else
        {
            light.PositionAndRange = source;
            light.ColorAndIntensity = LocalColorAndIntensity[inlineIndex];
            light.DirectionAndOuterCosine = LocalDirectionAndOuterCosine[inlineIndex];
            light.ConeAndType = LocalConeAndType[inlineIndex];
        }
        const float lineLength = max(light.ConeAndType.y - 1.0f, 0.0f);
        const uint taps = lineLength > 0 ? 3u : 1u;
        float3 extent = 0;
        [branch] if (lineLength > 0)
            extent = StripSampleExtent(light.DirectionAndOuterCosine.xyz, lineLength, light.ConeAndType.w);
        // Use the complete sampled segment for the early rejection. A lamp
        // outside the view can still illuminate the surface, and one end of a
        // line can be above the plane even when the centre is behind it.
        const float emitter = light.ConeAndType.z;
        const bool oneSided = coat.LayerWeight <= 0 && MaterialClearcoat.z <= 0 && BoundsRadiusAndPadding.w <= 0;
        if (oneSided && dot(offset,normal)+abs(dot(extent,normal)) < -emitter - 1e-5f)
            continue;
        // The angular cutoff is independent of visibility. Reject only when
        // even the best projection of the entire segment cannot reach the
        // cone at the closest possible distance. Keep the per-node test below.
        const float4 spot = light.DirectionAndOuterCosine;
        [branch] if (light.ConeAndType.y != 0 && spot.w >= 0)
        {
            const float nearest = max(0, length(offset) - length(extent));
            const float along = dot(-offset, spot.xyz) + abs(dot(extent, spot.xyz));
            const float margin = 1e-5f * (1.0f + source.w + lineLength);
            if (along + margin < nearest * spot.w) continue;
        }
        const float visibility = LocalVisibility(i,-offset,source.w,geometricNormal,max(emitter,.125f*lineLength),extent);
        [branch] if (visibility <= 0.0f) continue;
        float3 radianceSum = 0;
        [loop] for (uint node=0; node<taps; ++node)
        {
            const float4 samplePoint = taps == 1u ? float4(0,0,0,1) :
                StripOffset(extent, node);
            const float3 toLight = SafeNormalize(offset + samplePoint.xyz, normal);
            if (taps > 1u && oneSided && dot(offset + samplePoint.xyz, normal) < -emitter - 1e-5f)
                continue;
            const float distance2 = dot(offset + samplePoint.xyz, offset + samplePoint.xyz);
            float weight = rangeFade * rangeFade / max(distance2, max(0.05f, emitter * emitter));
            if (light.ConeAndType.y != 0.0f)
            {
                const float4 cone = light.DirectionAndOuterCosine;
                const float t = saturate((dot(-toLight, cone.xyz) - cone.w) /
                    max(light.ConeAndType.x - cone.w, 1e-4f));
                if (t <= 0.0f)
                    continue;
                weight *= t * t * (3.0f - 2.0f * t);
            }
            const float4 radiance = light.ColorAndIntensity;
            float3 incident = toLight;
            float width = roughness;
            ClearcoatLayer lightCoat = coat;
            [branch] if (emitter > 0.0f)
            {
                const float sine = saturate(emitter * rsqrt(max(distance2, 1e-8f)));
                const float cosine = dot(normal, toLight);
                // The direct lobe is integrated around the disk's visible portion.
                // Thin transmission and skin already have a wrapped diffuse lobe.
                [branch] if (abs(cosine) < sine && MaterialClearcoat.z <= 0)
                {
                    const float average = DiskIrradianceCosine(cosine, sine);
                    const float3 tangent = toLight - cosine * normal;
                    incident = normal * average + tangent * sqrt(saturate(1.0f - average * average) /
                        max(1e-6f, 1.0f - cosine * cosine));
                }
                // Broaden the normalized GGX lobe in slope space. The emitter's
                // angular variance is measured in half-vector space.
                const float variance = .0625f * sine * sine;
                const float alpha = roughness * roughness;
                width = saturate(sqrt(sqrt(alpha * alpha + variance)));
                const float layerAlpha = coat.Roughness * coat.Roughness;
                lightCoat.Roughness = saturate(sqrt(sqrt(layerAlpha * layerAlpha + variance)));
            }
            float3 response = EvaluateLayeredDirectLight(baseColor, metallic, width, normal, viewDirection, incident, specular, lightCoat);
            [branch] if (BoundsRadiusAndPadding.z>0 && BoundsRadiusAndPadding.w>0 &&
                         coat.LayerWeight>0 && emitter>0)
            {
                // A finite emitter occupies a disk around the reflected ray. A
                // narrow lobe on a wet eye can be much smaller than this disk.
                // Integrate its angular footprint instead of sampling only the centre.
                float solid = saturate(emitter*emitter/max(distance2,1e-6f));
                float separation = max(0,2-2*dot(reflect(-viewDirection,coat.Normal),toLight));
                float feather = min(.98f, 2*coat.Roughness*coat.Roughness+rsqrt(max(distance2,1e-5f))*.002f);
                float w = max(.0001f,feather*feather+solid);
                float disk = 1-smoothstep(.36f*w,1.69f*w,separation);
                float peak = coat.LayerWeight*disk/(3.14159265f*w);
                float3 substrate = EvaluateDirectLight(baseColor,metallic,width,normal,viewDirection,incident,specular);
                response = lerp(response,substrate*(1-coat.LayerWeight)+peak*saturate(dot(coat.Normal,toLight)),
                                .76f*saturate(BoundsRadiusAndPadding.w));
            }
            radianceSum += response * radiance.rgb * (radiance.a * weight * samplePoint.w);
        }
        direct += radianceSum * visibility;
    }
    return direct;
}

float4 EvaluateThinGlass(float3 position, float3 normal, float3 viewDirection, float4 tint, float roughness, float shadow)
{
    // A dielectric sheet composites straight alpha over the already lit scene.
    // BaseColor alpha describes the colored surface contribution at normal incidence.
    const float ior = clamp(MaterialTransmission.y,1.0f,2.5f);
    const float eta = (ior-1)/(ior+1);
    const float faceReflectance = MaterialTransmission.x > 0 ? eta*eta : 0.04f;
    const float front = faceReflectance + (1.0f - faceReflectance) *
        pow(1.0f - saturate(dot(normal, viewDirection)), 5.0f);
    // A pane has two interfaces. Sum the incoherent internal reflections, with
    // absorption on each transit. At zero tint and normal incidence R = 2F/(1+F).
    const float paneTransmission = 1.0f - saturate(tint.a);
    const float transmitted = (1.0f - front) * (1.0f - front) * paneTransmission /
        max(1e-5f, 1.0f - front * front * paneTransmission * paneTransmission);
    const float fresnel = saturate(front * (1.0f + transmitted * paneTransmission));
    const float opacity = saturate(1.0f - transmitted);
    const float bodyWeight = max(0.0f, opacity - fresnel);
    const float3 reflectedView = reflect(-viewDirection, normal);
    const float skyWeight = lerp(saturate(reflectedView.z * 0.5f + 0.5f), 0.5f, roughness * roughness);
    float3 reflectedEnvironment = lerp(GroundColor.rgb, SkyColorAndIntensity.rgb, skyWeight);
    if ((LightingOptions.w & 2u) != 0u)
    {
        uint width, height, mips;
        EnvironmentMap.GetDimensions(0u, width, height, mips);
        reflectedEnvironment = ReflectedRadiance(position, reflectedView,
            RoughEnvironmentMip(float(max(mips, 1u) - 1u), roughness), roughness);
    }
    const float3 directional = EvaluateDirectLight(0.0f, 0.0f, roughness, normal, viewDirection,
        LightDirectionAndEnabled.xyz, MaterialSpecular) * LightColorAndIntensity.rgb * LightColorAndIntensity.w * shadow;
    const float3 local = EvaluateLocalLights(position, 0.0f, 0.0f, roughness, normal, viewDirection, MaterialSpecular, (ClearcoatLayer)0, normal);
    // Transmission attenuates the existing background. The tinted film only
    // scatters incident light, otherwise dark windows glow like a matte diffuser.
    const float scatter = UsesHdrEnvironmentMap() ?
        (.018f + .060f * roughness) * saturate(SkyColorAndIntensity.w) : .32f;
    const float3 color = (tint.rgb * bodyWeight * scatter +
        reflectedEnvironment * (SkyColorAndIntensity.w * fresnel) +
        (directional + local) * (1.0f + transmitted * paneTransmission)) / max(opacity, 1e-4f);
    // The second interface is locally parallel to the first. The emerging ray
    // travels parallel to the incident ray, displaced by the optical path.
    // Actual inner and outer surfaces are represented by one continuous shell.
    [branch] if (MaterialTransmission.x > 0 && (LightingOptions.w & 1024u))
    {
        const float3 inside = refract(-viewDirection, normal, rcp(ior));
        const float path = MaterialTransmission.x / max(.28f, -dot(inside,normal));
        const float3 offset = path*(inside - viewDirection*dot(inside,viewDirection));
        const float4 a = mul(float4(position,1),ViewProjection);
        const float4 b = mul(float4(position+offset,1),ViewProjection);
        const float2 uv = b.xy / max(.001f,b.w)*float2(.5f,-.5f)+.5f;
        const float2 size = ViewportSize.xy;
        const float edge = min(min(uv.x,1-uv.x)*size.x,min(uv.y,1-uv.y)*size.y);
        [branch] if (edge > 1 && b.w > .02f)
        {
            // A refracted sample must be behind the pane. Reject the entire
            // bilinear footprint at foreground silhouettes to prevent halos.
            const int2 px = int2(uv*size-.5f);
            const float4 depths = float4(RadianceHistory.Load(int3(px,0)).w,
                RadianceHistory.Load(int3(px+int2(1,0),0)).w,
                RadianceHistory.Load(int3(px+int2(0,1),0)).w,
                RadianceHistory.Load(int3(px+int2(1,1),0)).w);
            const float4 z = lerp(65000.0f,depths,step(.0001f,depths));
            const float gap = min(min(z.x,z.y),min(z.z,z.w))-a.w;
            const float trust = smoothstep(1,5,edge)*smoothstep(.0006f,.004f,gap);
            // The body tint models attenuation over a 10 mm optical path.
            // Preserve some real layer transmittance for nearer overlapping shells.
            const float3 beer = exp(-max(0.0f,1.0f-tint.rgb)*saturate(tint.a)*path*100);
            const float3 behind = RadianceHistory.SampleLevel(EnvironmentSampler,uv,0).rgb;
            const float w = .89f * trust * transmitted;
            return float4(clamp((color*opacity+behind*beer*w)/max(.0001f,opacity+w),0,65504),opacity+w);
        }
    }
    return float4(clamp(color, 0.0f, 65504.0f), opacity);
}

float3 AerialPerspective(float3 radiance, float3 cameraToSurface)
{
    const float density = SunShadowParameters.y;
    if (density <= 0.0f || SkyColorAndIntensity.w <= 0.0f || LightingOptions.x != 0u)
        return radiance;
    // Smooth onset keeps all interior materials and their contact edges local.
    const float distance = length(cameraToSurface);
    const float path = max(distance - 8.0f, 0.0f) * smoothstep(8.0f, 40.0f, distance);
    const float forward = saturate(dot(cameraToSurface, LightDirectionAndEnabled.xyz) / max(distance,.001f));
    // Integrate an exponential density falloff along the view ray. Camera-relative
    // positions keep the result continuous across origin changes on the hillside.
    const float rise = clamp(cameraToSurface.z / 41.f, -.75f, 3.5f);
    const float column = abs(rise) < .01f ? 1 - .5f*rise : (1-exp(-rise))/rise;
    const float depth = density*path*column*(1.0f + .58f*smoothstep(10.0f,48.0f,distance));
    // Henyey-Greenstein forward lobe, g=.62, normalised to one at the sun.
    const float den = 1.3844f-1.24f*forward;
    const float aureole = .054872f*rsqrt(den)/den;
    const float3 sky = SkyColorAndIntensity.xyz * SkyColorAndIntensity.w * float3(.72f, .855f, 1.06f);
    const float3 haze = sky + (.012f + .159f*aureole)*LightColorAndIntensity.rgb * LightColorAndIntensity.w;
    const float3 transmittance = exp2(-1.442695f * depth * float3(.89f,1.f,1.14f));
    return lerp(haze, radiance, transmittance);
}

// Integrate variation of the unit normal over a pixel footprint. The
// perceptual roughness is sqrt(alpha), so add the slope variance to
// alpha squared, not directly to the material channel. Limit silhouette
// broadening on thin chrome and keep a constant normal exactly unchanged.
float FootprintRoughness(float roughness, float3 unitNormal)
{
    const float3 dx = ddx_fine(unitNormal);
    const float3 dy = ddy_fine(unitNormal);
    const float variance = (dot(dx, dx) + dot(dy, dy)) * (1.0f / 12.0f);
    const float alpha = roughness * roughness;
    return sqrt(sqrt(saturate(alpha * alpha + min(.0144f, 2.0f * variance))));
}

float4 LightSurface(PSInput input, float3 geometricNormal, float3 normal, float3 viewDirection, float3 baseColor,
    float metallic, float roughness, float occlusion, float4 screenDiffuse, float shadow, float3 emissive,
    float4 specular, float coatWidth, float opacity, uint debugView)
{
    const float3 lightDirection = LightDirectionAndEnabled.xyz;
    float skyVisibility;
    const float3 volume = EvaluateDiffuseGI(input.WorldPosition, geometricNormal, normal,
        (LightingOptions.w & 16u) != 0u && debugView != 6u, skyVisibility);
    // Replace only the supported fraction of the low-frequency probe. The
    // horizon term already integrated visibility, so avoid applying SSAO twice.
    const float3 indirect = (volume * occlusion * (1-saturate(screenDiffuse.w)) +
        screenDiffuse.rgb * (.74f*saturate(occlusion+.25f))) * baseColor * (1-metallic);
    if (debugView == 6u)
        return float4(indirect, 1.0f);
    float3 coatNormal = geometricNormal;
    [branch] if (BoundsRadiusAndPadding.z > 0.0f)
    {
        // The cornea has stronger curvature than the underlying globe.
        // Approximate its refractive cap with a continuous tangent-frame bulge
        // and evaluate both environment reflections and real emitter highlights.
        const float2 iris = input.UV - .5f;
        const float3 t = SafeNormalize(input.WorldTangent.xyz - geometricNormal*dot(geometricNormal,input.WorldTangent.xyz),float3(1,0,0));
        const float3 chartV = EyeChartV(geometricNormal,t,input.WorldTangent.w);
        const float cap = 1.0f-smoothstep(.123f,.184f,length(iris));
        const float3 radial = iris.x*t+iris.y*chartV;
        // On the cornea the larger curvature decouples the reflected source from
        // the much flatter refracted iris. Ease the join into the sclera.
        coatNormal = SafeNormalize(geometricNormal+radial*((1.36f+1.26f*BoundsRadiusAndPadding.w)*cap),geometricNormal);
        normal = SafeNormalize(normal-radial*(1.05f*cap),normal);
    }
    ClearcoatLayer coat = BuildClearcoat(debugView == 1u ? 0.0f : float2(MaterialClearcoat.x, coatWidth), coatNormal, viewDirection);
    [branch] if (BoundsRadiusAndPadding.y > 0 && debugView == 0u)
        coat.Strand = SafeNormalize(cross(normal, input.WorldTangent.xyz),0);
    const float3 direct = EvaluateLayeredDirectLight(baseColor, metallic, roughness, normal,
        viewDirection, lightDirection, specular, coat) * LightColorAndIntensity.rgb * LightColorAndIntensity.a * shadow +
        EvaluateLocalLights(input.WorldPosition, baseColor, metallic, roughness, normal, viewDirection, specular, coat, geometricNormal);
    const float3 ambient = EvaluateLayeredEnvironment(input.WorldPosition,baseColor, metallic, roughness,
        normal, viewDirection, occlusion, specular, skyVisibility, coat, geometricNormal);
    // A polished emitter behind a dielectric diffuser loses radiance at
    // grazing angles. The lobe 2*cos^2(theta) integrates to unity over the
    // projected hemisphere. Keep rough and non-emitting surfaces unchanged.
    [branch] if (LightingOptions.y != 0u && debugView == 0u && MaxChannel(emissive) > .04f)
    {
        const float mu = saturate(dot(geometricNormal,viewDirection));
        const float lobe = (1.0f-metallic)*(1.0f-smoothstep(.24f,.68f,roughness));
        const float coated = lobe * smoothstep(.04f,.55f,MaxChannel(emissive));
        emissive *= lerp(1.0f, .16f+1.68f*mu*mu,coated);
    }
    const float3 surface = max(direct + ambient + indirect * (1.0f - coat.LayerWeight) + (debugView == 1u ? 0.0f : emissive), 0.0f);
    const float3 radiance = AerialPerspective(surface, input.WorldPosition - CameraWorldPosition.xyz);
    const float3 color = LightingOptions.y != 0u ? min(radiance, 65504.0f) :
        EncodeSrgb(radiance / (1.0f + radiance));
    // In the opaque HDR target only, a negative alpha carries material wrap
    // to the camera resolve. Transmission masks, cloth and glass are excluded.
    const bool scattering = SunShadowParameters.w > 0 && LightingOptions.y != 0u && debugView == 0u &&
        MaterialEmissive.w < 0 && MaterialClearcoat.z > 0 && MaterialClearcoat.w <= 0;
    float tissue = MaterialClearcoat.z;
    // A separate negative range keeps portrait filtering off nearby food and cloth.
    if (BoundsRadiusAndPadding.w > 0 && BoundsRadiusAndPadding.y == 0 && BoundsRadiusAndPadding.z == 0)
        tissue = 1.0f + tissue * BoundsRadiusAndPadding.w;
    return float4(color, scattering ? -tissue : opacity);
}

#if defined(ANT_STORE_SURFACE)
struct SurfaceOutputs
{
    float4 Header : SV_Target0;
    float4 Position : SV_Target1;
    float4 GeometricNormal : SV_Target2;
    float4 Normal : SV_Target3;
    float4 BaseColor : SV_Target4;
};

[earlydepthstencil]
SurfaceOutputs PSStore(PSInput input, bool frontFace : SV_IsFrontFace)
{
    const bool alphaDiscard = false;
#else
float4 ShadeBasePass(PSInput input, bool frontFace, bool alphaDiscard)
{
#endif
    const float3 vertexNormal = SafeNormalize(input.Normal, float3(0.0f, 0.0f, 1.0f));
    const float faceSign = frontFace ? 1.0f : -1.0f;
    const float3 geometricNormal = vertexNormal * faceSign;
    float3 normal = vertexNormal;
    float4 albedo = 1.0f;
    float metallic = MaterialParameters.x;
    float roughness = MaterialParameters.y;
    float occlusion = 1.0f;

#if ANT_TEXTURED_BASE_COLOR
    const uint textureFlags = PrimitiveIds.w;
    if ((textureFlags & 1u) != 0u)
    {
        float2 pigmentUV = input.UV;
        [branch] if (BoundsRadiusAndPadding.z > 0.0f)
        {
            // A convex corneal surface and a recessed pigment plane share the
            // same 34 mm UV projection. Keep the whites fixed at the limbus.
            const float3 t = SafeNormalize(input.WorldTangent.xyz - dot(input.WorldTangent.xyz, vertexNormal) * vertexNormal,
                float3(1,0,0));
            const float3 chartV = EyeChartV(vertexNormal,t,input.WorldTangent.w);
            const float3 v = SafeNormalize(CameraWorldPosition.xyz-input.WorldPosition,vertexNormal);
            const float2 transmitted = float2(dot(v,t),dot(v,chartV)) / 1.376f;
            const float depth = BoundsRadiusAndPadding.z * (2.8f/34.0f) *
                (1-smoothstep(.11f,.177f,length(input.UV-.5f)));
            pigmentUV -= depth * transmitted * rsqrt(max(.001f,1-dot(transmitted,transmitted)));
            // At oblique angles, keep the iris within the aperture of the cornea.
            const float radius = length(input.UV-.5f);
            const float aperture = (1.0f-smoothstep(.123f,.188f,radius))*BoundsRadiusAndPadding.w;
            const float span = length(pigmentUV-.5f);
            const float over = saturate((span-.161f)/.031f);
            pigmentUV = lerp(pigmentUV,input.UV,over*aperture);
        }
#if ANT_VIRTUAL_TEXTURE
        if ((PrimitiveIds.w & (1u << 16)) != 0u)
            albedo = SampleVirtualTexture(VirtualAlbedoAtlas, VirtualAlbedoTable, VirtualAlbedoFeedback,
                AlbedoTexture, MaterialSampler, pigmentUV, input.Position, 0u);
        else
#endif
            albedo = AlbedoTexture.Sample(MaterialSampler, pigmentUV);
    }
    if ((textureFlags & 2u) != 0u)
    {
        float3 texel;
#if ANT_VIRTUAL_TEXTURE
        if ((PrimitiveIds.w & (1u << 17)) != 0u)
            texel = SampleVirtualTexture(VirtualNormalAtlas, VirtualNormalTable, VirtualNormalFeedback,
                NormalTexture, MaterialSampler, input.UV, input.Position, 0u).xyz;
        else
#endif
            texel = NormalTexture.Sample(MaterialSampler, input.UV).xyz;
        float3 tangentNormal = texel * 2.0f - 1.0f;
        tangentNormal.xy *= MaterialParameters.z;
        normal = ApplyNormalMap(input, vertexNormal, tangentNormal);
    }
    if ((textureFlags & 4u) != 0u)
    {
        float3 orm;
#if ANT_VIRTUAL_TEXTURE
        if ((PrimitiveIds.w & (1u << 18)) != 0u)
            orm = SampleVirtualTexture(VirtualOrmAtlas, VirtualOrmTable, VirtualOrmFeedback,
                OrmTexture, MaterialSampler, input.UV, input.Position, 0u).rgb;
        else
#endif
            orm = OrmTexture.Sample(MaterialSampler, input.UV).rgb;
        occlusion = orm.r;
        roughness *= orm.g;
        metallic *= orm.b;
    }
#endif

    [branch] if (MaterialTransmission.z > 0 && LightingOptions.x == 0u)
    {
        // Local UVs keep the waves attached to the serving vessel as the eye moves.
        const float2 d = input.UV-.5f;
        const float r = max(.0001f,length(d));
        const float phase = ViewportSize.w;
        const float2 slope = d/r*cos(r*39-5*phase) +
            float2(.56f,-.37f)*cos(dot(d,float2(31,-18))+7*phase);
        const float strength = MaterialTransmission.z*(1-smoothstep(.36f,.5f,r));
        normal = normalize(normal+float3(slope*strength,0));
    }
    // Evaluate derivatives before masking cutouts. The clearcoat rides on
    // the geometric surface rather than the substrate's normal texture.
    if (LightingOptions.x == 0u && LightingOptions.y != 0u)
        roughness = FootprintRoughness(roughness, normal);
    float coatWidth = MaterialClearcoat.y;
    [branch] if (LightingOptions.x == 0u && MaterialClearcoat.x > 0.0f)
        coatWidth = FootprintRoughness(coatWidth, vertexNormal);

    if (alphaDiscard && MaterialEmissive.w >= 0.0f)
        clip(MaterialBaseColor.a * albedo.a - MaterialEmissive.w);
    normal *= faceSign;
#if defined(ANT_STORE_SURFACE)
    // Keep material and shadow derivatives on the original triangle's quad.
    // Only ordinary opaque, lit surfaces participate. Direct light, probe
    // visibility, local lights and reflections are evaluated in screen order.
    const float3 sun = LightDirectionAndEnabled.xyz;
    const float visibility = SampleDirectionalShadow(input.WorldPosition, geometricNormal, sun, dot(normal, sun) > 0);
    SurfaceOutputs result;
    result.Header = float4(BoundsOrigin.w, MaterialBaseColor.a * albedo.a, (PrimitiveIds.z & 512u) != 0, -65504.0f);
    result.Position = float4(input.WorldPosition, visibility);
    result.GeometricNormal = float4(geometricNormal, occlusion);
    result.Normal = float4(normal, clamp(roughness, .05f, 1.f));
    result.BaseColor = float4(saturate(MaterialBaseColor.rgb *
        (MaterialParameters.w != 0 ? albedo.rgb : DecodeSrgb(albedo.rgb))), saturate(metallic));
    return result;
}
#else
    const uint debugView = LightingOptions.x;
    if (debugView == 2u)
    {
        if (ShadowBiasAndEnabled.w == 0.0f) return float4(0, 0, 0, 1);
        uint width, height;
        if (VirtualShadowInfo.z != 0u)
            VirtualShadowDepth.GetDimensions(width, height);
        else
            ShadowMap.GetDimensions(width, height);
        const uint2 extent = max(uint2(width, height), 1u);
        const uint2 pixel = min(uint2(saturate(input.UV) * extent), extent - 1u);
        const float depth = VirtualShadowInfo.z != 0u ? VirtualShadowDepth.Load(int3(pixel, 0)) :
            ShadowMap.Load(int3(pixel, 0));
        return float4(depth, depth, depth, 1.0f);
    }
    if (debugView == 3u)
    {
        return float4(normal * 0.5f + 0.5f, 1.0f);
    }
    if (debugView == 9u)
        return (PrimitiveIds.z & 0x400u) != 0u ? float4(1,1,1,1) : float4(0,0,0,1);
    // Unorm target cleared to zero. The diagnostic PSO adds one red code per surviving
    // fragment without depth rejection, so 255 is a lower bound for saturated pixels.
    if (debugView == 10u)
        return float4(1.0f/255.0f,0,0,1);
    if (debugView == 5u)
    {
        const bool selected = (PrimitiveIds.z & 0x100u) != 0u;
        return selected ? float4(1.0f, 0.65f, 0.12f, 1.0f) :
            float4(MaterialBaseColor.rgb * albedo.rgb * 0.2f, 1.0f);
    }

    const float3 lightDirection = LightDirectionAndEnabled.xyz;
#if defined(ANT_THIN_GLASS)
    const bool thinGlass = true;
#elif ANT_VIRTUAL_TEXTURE && !defined(ANT_STANDARD_SURFACE)
    const bool thinGlass = (PrimitiveIds.w & (1u << 19)) != 0u;
#else
    const bool thinGlass = false;
#endif
    float2 screenVisibility = 1.0f;
    float4 screenDiffuse = 0.0f;
    if ((LightingOptions.w & 128u) && !thinGlass)
        screenVisibility = ReadScreenVisibility(input.Position.xy, mul(float4(input.WorldPosition,1), View).z,screenDiffuse);
    if (debugView == 7u || debugView == 8u)
        return float4((debugView == 7u ? screenVisibility.x : screenVisibility.y).xxx, 1.0f);
    // Baked and geometric visibility can describe the same crease.
    occlusion = min(occlusion, screenVisibility.x);
    // Portrait tissue and hair transport energy past the geometric terminator.
    // Skipping the shadow lookup there would turn occluded sunlight back on
    // at the wrap cutoff, even inside closed rooms.
    const bool portraitBacklight = BoundsRadiusAndPadding.w > 0.0f &&
        (MaterialClearcoat.z > 0.0f || BoundsRadiusAndPadding.y > 0.0f);
    const bool needsSun = debugView == 4u || (debugView != 6u && (thinGlass ||
        portraitBacklight ||
        dot(normal, lightDirection) > -(debugView == 0u ? MaterialClearcoat.z : 0.0f) ||
        (debugView == 0u && MaterialEmissive.w >= 0 && MaterialClearcoat.z > 0) ||
        (MaterialClearcoat.x > 0.0f && dot(geometricNormal, lightDirection) > 0.0f)));
    // The observer can move across a two-sided leaf. Bias towards the
    // illuminant in either case, otherwise the receiver jumps across its caster.
    const bool thinReceiver = MaterialEmissive.w >= 0 && MaterialClearcoat.z > 0 && BoundsRadiusAndPadding.w <= 0;
    const float3 sunNormal = thinReceiver ?
        (dot(vertexNormal, lightDirection) < 0 ? -vertexNormal : vertexNormal) : geometricNormal;
    const float shadow = min(SampleDirectionalShadow(input.WorldPosition, sunNormal, lightDirection, needsSun), screenVisibility.y);
    if (debugView == 4u)
    {
        return float4(shadow, shadow, shadow, 1.0f);
    }

    // LocalToWorld maps into the same camera-relative world as ViewProjection.
    const float3 viewDirection = SafeNormalize(CameraWorldPosition.xyz - input.WorldPosition, normal);
    if (thinGlass)
    {
        const float3 tint = saturate(MaterialBaseColor.rgb *
            (MaterialParameters.w != 0.0f ? albedo.rgb : DecodeSrgb(albedo.rgb)));
        [branch] if (MaterialTransmission.w > 0.0f)
        {
            // Two advected scales, zero density at both ends and at the sheet boundary.
            const float h = saturate(1-input.UV.y);
            const float phase = ViewportSize.w;
            const float flow = sin(7*h-3*phase)+.37f*sin(18*h-7*phase);
            const float x = input.UV.x*2-1 + h*.29f*flow;
            const float turbulence = .67f+.23f*sin(14*h-8*phase+6*x)+.1f*sin(29*h-11*phase-8*x);
            const float profile = exp2(-7*x*x/max(.094f,.2f+h))*smoothstep(0,.17f,h)*
                (1-smoothstep(.33f,1,h))*(1-smoothstep(.37f,.5f,abs(input.UV.x-.5f)));
            const float strength = saturate(profile*turbulence*MaterialTransmission.w);
            const float3 vapor = tint*(.22f+SkyColorAndIntensity.w*.26f+.074f*LightColorAndIntensity.w*shadow);
            return float4(LightingOptions.y != 0u ? vapor : EncodeSrgb(vapor/(1+vapor)),strength);
        }
        float4 glass = EvaluateThinGlass(input.WorldPosition, normal, viewDirection,
            float4(tint, MaterialBaseColor.a * albedo.a), clamp(roughness, 0.08f, 1.0f), shadow);
        glass.rgb = AerialPerspective(glass.rgb, input.WorldPosition - CameraWorldPosition.xyz);
        return LightingOptions.y != 0u ? glass : float4(EncodeSrgb(glass.rgb / (1.0f + glass.rgb)), glass.a);
    }

    const float3 emissive = max(MaterialEmissive.rgb, 0.0f) * (1.0f + LocalLightBufferOrigin.w);
    if (LightDirectionAndEnabled.w == 0.0f && SkyColorAndIntensity.w == 0.0f &&
        LightingOptions.z == 0u && debugView == 0u &&
        (LightingOptions.y == 0u || (LightingOptions.w & 1u) != 0u))
    {
        const float3 displayAlbedo = MaterialParameters.w != 0.0f ? EncodeSrgb(albedo.rgb) : albedo.rgb;
        const float3 fallback = MaterialBaseColor.rgb * displayAlbedo + emissive;
        const float3 color = LightingOptions.y != 0u ? DecodeSrgb(clamp(fallback, 0.0f, 64.0f)) : fallback;
        return float4(color, MaterialBaseColor.a * albedo.a);
    }

    const float3 baseColor = debugView == 1u ? float3(0.65f, 0.65f, 0.65f) :
        saturate(MaterialBaseColor.rgb * (MaterialParameters.w != 0.0f ? albedo.rgb : DecodeSrgb(albedo.rgb)));
    metallic = debugView == 1u ? 0.0f : saturate(metallic);
    roughness = debugView == 1u ? 0.5f : clamp(roughness, 0.05f, 1.0f);
    return LightSurface(input, geometricNormal, normal, viewDirection, baseColor, metallic, roughness,
        occlusion, screenDiffuse, shadow, emissive, debugView == 1u ? 1.0f : MaterialSpecular,
        coatWidth, MaterialBaseColor.a * albedo.a, debugView);
}

float4 PSMain(PSInput input, bool frontFace : SV_IsFrontFace) : SV_TARGET
{
#if defined(ANT_STANDARD_SURFACE)
    return ShadeBasePass(input, frontFace, false);
#else
    return ShadeBasePass(input, frontFace, true);
#endif
}

#if ANT_VIRTUAL_TEXTURE
[earlydepthstencil]
float4 PSOpaqueVirtualTexture(PSInput input, bool frontFace : SV_IsFrontFace) : SV_TARGET
{
    return ShadeBasePass(input, frontFace, false);
}
#endif
#endif
