#include "DiffuseGICommon.ash"
#include "LocalLights.ash"

cbuffer DiffuseGIUpdate : register(b0)
{
    float4 ProbeOriginSpacing;
    uint4 ProbeGridAndNodes;
    float4 TraceDistanceAndBias; // w is the current preset's emission scale minus one.
    float4 SunDirection;
    float4 SunRadiance;
    uint4 TraceCounts;
    uint4 TraceBatch;
    float4 SkyHorizon;
    float4 SkyZenith;
};

cbuffer DiffuseGIInvalidateLocal : register(b1)
{
    uint4 LocalProbeLayout;
    uint4 RemovedLocalLights;
};

ByteAddressBuffer TraceNodes : register(t0);
ByteAddressBuffer TraceTriangles : register(t1);
ByteAddressBuffer TraceOpacity : register(t2);
ByteAddressBuffer MovingTraceNodes : register(t3);
ByteAddressBuffer MovingTraceTriangles : register(t4);
ByteAddressBuffer MovingTraceOpacity : register(t5);
ByteAddressBuffer ProbeUpdates : register(t6);
ByteAddressBuffer RayInput : register(t7);
ByteAddressBuffer StaticTraceDirectory : register(t8);
ByteAddressBuffer GILocalLights : register(t9);
ByteAddressBuffer LocalInvalidations : register(t10);
ByteAddressBuffer MovingTraceDirectory : register(t11);
RWByteAddressBuffer ProbeOutput : register(u0);
RWByteAddressBuffer RayOutput : register(u1);

static const uint NoTriangle = 0xffffffffu;
static const uint PendingStaticSurface = 0xfffffffeu;
static const uint MovingTriangle = 0x80000000u;

bool IntersectBounds(float3 origin, float3 inverseDirection, float3 lower, float3 upper, float maximum)
{
    const float3 a = (lower - origin) * inverseDirection;
    const float3 b = (upper - origin) * inverseDirection;
    const float3 near = min(a, b);
    const float3 far = max(a, b);
    return max(max(near.x, near.y), max(near.z, 0.0f)) <= min(min(far.x, far.y), min(far.z, maximum));
}

float ReadOpacity(bool moving, uint address)
{
    const uint word = moving ? MovingTraceOpacity.Load(address & ~3u) : TraceOpacity.Load(address & ~3u);
    return float((word >> ((address & 3u) * 8u)) & 255u) * (1.0f / 255.0f);
}

bool PassesOpacityMask(bool moving, uint triangleAddress, float u, float v, uint opacityBase)
{
    // Moving entries prefix their 48-byte masks with 48-byte immutable face records.
    const uint mask = moving ? MovingTraceOpacity.Load(triangleAddress + 28u) : TraceTriangles.Load(triangleAddress + 76u);
    if (mask == 0xffffffffu)
        return true;
    const uint address = opacityBase + mask * 48u;
    const float4 uvAndEdge = asfloat(moving ? MovingTraceOpacity.Load4(address) : TraceOpacity.Load4(address));
    const float4 edgeAndFactors = asfloat(moving ? MovingTraceOpacity.Load4(address + 16u) : TraceOpacity.Load4(address + 16u));
    const uint3 textureInfo = moving ? MovingTraceOpacity.Load3(address + 32u) : TraceOpacity.Load3(address + 32u);
    const float2 uv = uvAndEdge.xy + uvAndEdge.zw * u + edgeAndFactors.xy * v;
    const float2 position = frac(uv) * float2(textureInfo.yz) - 0.5f;
    const int2 size = int2(textureInfo.yz);
    int2 a = int2(floor(position));
    a += int2(a.x < 0 ? size.x : 0, a.y < 0 ? size.y : 0);
    const int2 b = int2(a.x + 1 == size.x ? 0 : a.x + 1, a.y + 1 == size.y ? 0 : a.y + 1);
    const uint rowA = opacityBase + textureInfo.x + uint(a.y) * textureInfo.y;
    const uint rowB = opacityBase + textureInfo.x + uint(b.y) * textureInfo.y;
    const float2 weight = frac(position);
    const float alphaA = lerp(ReadOpacity(moving, rowA + uint(a.x)), ReadOpacity(moving, rowA + uint(b.x)), weight.x);
    const float alphaB = lerp(ReadOpacity(moving, rowB + uint(a.x)), ReadOpacity(moving, rowB + uint(b.x)), weight.x);
    return lerp(alphaA, alphaB, weight.y) * edgeAndFactors.z >= edgeAndFactors.w;
}

float IntersectTriangle(bool moving, uint triangleBase, uint localIndex, float3 origin, float3 direction,
    float maximum, uint opacityBase)
{
    uint offset;
    float3 a, edge1, edge2;
    if (moving)
    {
        offset = opacityBase + localIndex * 48u;
        const uint3 indices = (triangleBase + MovingTraceOpacity.Load3(offset)) * 12u;
        a = asfloat(MovingTraceTriangles.Load3(indices.x));
        edge1 = asfloat(MovingTraceTriangles.Load3(indices.y)) - a;
        edge2 = asfloat(MovingTraceTriangles.Load3(indices.z)) - a;
    }
    else
    {
        offset = (triangleBase + localIndex) * 80u;
        a = asfloat(TraceTriangles.Load3(offset));
        edge1 = asfloat(TraceTriangles.Load3(offset + 16u));
        edge2 = asfloat(TraceTriangles.Load3(offset + 32u));
    }
    const float3 p = cross(direction, edge2);
    const float denominator = dot(edge1, p);
    if (abs(denominator) <= 1e-9f)
        return maximum;
    const float inverse = rcp(denominator);
    const float3 edge = origin - a;
    const float u = dot(edge, p) * inverse;
    if (u < 0.0f || u > 1.0f)
        return maximum;
    const float3 q = cross(edge, edge1);
    const float v = dot(direction, q) * inverse;
    if (v < 0.0f || u + v > 1.0f)
        return maximum;
    const float distance = dot(edge2, q) * inverse;
    if (distance <= 1e-5f || distance >= maximum)
        return maximum;
    return PassesOpacityMask(moving, offset, u, v, opacityBase) ? distance : maximum;
}

uint TraceChunk(bool moving, uint start, uint triangleBase, uint opacityBase, uint count,
    float3 origin, float3 direction, float3 inverse, bool anyHit, inout float distance)
{
    uint nearest = NoTriangle;
    uint node = 0u;
    [loop]
    while (node < count)
    {
        const uint offset = (start + node) * 32u;
        const uint4 lo = moving ? MovingTraceNodes.Load4(offset) : TraceNodes.Load4(offset);
        const uint4 hi = moving ? MovingTraceNodes.Load4(offset + 16u) : TraceNodes.Load4(offset + 16u);
        const uint triangles = hi.w >> 28u;
        if (!IntersectBounds(origin, inverse, asfloat(lo.xyz), asfloat(hi.xyz), distance))
        {
            node = hi.w & 0x0fffffffu;
            continue;
        }
        if (triangles == 0u)
        {
            ++node;
            continue;
        }
        [loop]
        for (uint i = 0u; i < triangles; ++i)
        {
            const uint triangleIndex = triangleBase + lo.w + i;
            const float hit = IntersectTriangle(moving, triangleBase, lo.w + i, origin, direction, distance, opacityBase);
            if (hit >= distance) continue;
            if (anyHit) return triangleIndex;
            nearest = triangleIndex;
            distance = hit;
        }
        node = hi.w & 0x0fffffffu;
    }
    return nearest;
}

uint TraceDirectory(bool moving, float3 origin, float3 direction, float3 inverse, bool anyHit,
    inout float distance, out uint faceAddress)
{
    faceAddress = 0u;
    uint nearest = NoTriangle;
    uint index = 0u;
    const uint count = moving ? TraceCounts.w : ProbeGridAndNodes.w;
    [loop]
    while (index < count)
    {
        const uint address = index * (moving ? 64u : 48u);
        const uint4 lo = moving ? MovingTraceDirectory.Load4(address) : StaticTraceDirectory.Load4(address);
        const uint4 hi = moving ? MovingTraceDirectory.Load4(address + 16u) : StaticTraceDirectory.Load4(address + 16u);
        const float3 minimum = asfloat(lo.xyz), maximum = asfloat(hi.xyz);
        if (!IntersectBounds(origin, inverse, minimum, maximum, distance))
        {
            index = hi.w;
            continue;
        }
        if (lo.w == 0u)
        {
            ++index;
            continue;
        }
        uint hit;
        if (!moving && lo.w == 0xffffffffu)
        {
            // Missing static geometry blocks rays conservatively until its full
            // source triangles arrive. It cannot reflect or emit light.
            const float3 entry = min((minimum - origin) * inverse, (maximum - origin) * inverse);
            distance = min(distance, max(max(entry.x, entry.y), max(1e-5f, entry.z)));
            hit = PendingStaticSurface;
        }
        else
        {
            const uint3 block = moving ? MovingTraceDirectory.Load3(address + 32u) : StaticTraceDirectory.Load3(address + 32u);
            // Only translate the ray origin. Parametric distance, direction,
            // barycentrics and world normals are shared by both spaces.
            const float3 rayOrigin = moving ? origin - asfloat(MovingTraceDirectory.Load3(address + 48u)) : origin;
            hit = TraceChunk(moving, lo.w - 1u, block.x, block.y, block.z, rayOrigin, direction, inverse, anyHit, distance);
            if (moving && hit != NoTriangle)
                faceAddress = block.y + (hit - block.x) * 48u;
        }
        if (hit != NoTriangle)
        {
            if (anyHit) return hit;
            nearest = hit;
        }
        index = hi.w;
    }
    return nearest;
}

uint TraceScene(float3 origin, float3 direction, bool anyHit, inout float distance, out uint faceAddress)
{
    faceAddress = 0u;
    const float3 inverse = (step(0.0f, direction) * 2.0f - 1.0f) / max(abs(direction), 1e-8f);
    const uint stable = TraceDirectory(false, origin, direction, inverse, anyHit, distance, faceAddress);
    if (anyHit && stable != NoTriangle)
        return stable;
    const uint moving = TraceDirectory(true, origin, direction, inverse, anyHit, distance, faceAddress);
    return moving != NoTriangle ? moving | MovingTriangle : stable;
}

bool VisibleToLight(float3 surfacePosition, float3 normal, float3 direction, float distance)
{
    const float bias = TraceDistanceAndBias.y;
    distance = max(distance - bias, bias);
    uint unused;
    return TraceScene(surfacePosition + normal * bias, direction, true, distance, unused) == NoTriangle;
}

static const uint LocalGroups = 4u;
static const uint DirectionalLobes = 6u;
static const uint LobeBytes = 12u;
static const uint EndpointBytes = DirectionalLobes * LobeBytes;
static const uint RayBytes = (1u + LocalGroups) * 16u;
static const uint BaseProbeStart = 22u * 16u;
static const uint LocalGroupBytes = 2u * EndpointBytes + 8u;

// Base and local history retain both radiance blend endpoints. The pixel shader
// still reads the combined radiance in the existing prefix of each probe record.
uint BaseRadianceAddress(uint lobe, uint endpoint)
{
    return BaseProbeStart + endpoint * EndpointBytes + lobe * LobeBytes;
}

uint LocalRadianceAddress(uint group, uint lobe, uint endpoint)
{
    return BaseProbeStart + 2u * EndpointBytes + group * LocalGroupBytes + endpoint * EndpointBytes + lobe * LobeBytes;
}

uint ContributorsAddress(uint group, uint endpoint)
{
    return LocalRadianceAddress(group, 0u, 0u) + 2u * EndpointBytes + endpoint * 4u;
}

struct DiffuseGIRaySample
{
    float3 Base;
    uint DistanceAndFlags;
    float3 Local[LocalGroups];
    uint Contributors[LocalGroups];
};

struct DiffuseGIHitMaterial
{
    float3 Normal;
    float3 Albedo;
    bool BackFace;
    float3 Emission;
};

DiffuseGIHitMaterial LoadDiffuseHit(uint triangleIndex, uint faceAddress, float3 direction)
{
    DiffuseGIHitMaterial hit = (DiffuseGIHitMaterial)0;
    if (triangleIndex == NoTriangle || triangleIndex == PendingStaticSurface)
        return hit;
    const bool moving = (triangleIndex & MovingTriangle) != 0u;
    const uint index = triangleIndex & ~MovingTriangle;
    const uint offset = index * 80u;
    const float3 normal = moving ? asfloat(MovingTraceTriangles.Load3(index * 12u)) :
        asfloat(TraceTriangles.Load3(offset + 48u));
    hit.BackFace = dot(normal, direction) > 0.0f;
    const uint twoSided = moving ? MovingTraceOpacity.Load(faceAddress + 12u) : TraceTriangles.Load(offset + 12u);
    if (hit.BackFace && twoSided == 0u)
        return hit;
    hit.Normal = hit.BackFace ? -normal : normal;
    hit.BackFace = false;
    hit.Albedo = moving ? asfloat(MovingTraceOpacity.Load3(faceAddress + 16u)) :
        asfloat(uint3(TraceTriangles.Load(offset + 28u), TraceTriangles.Load(offset + 44u), TraceTriangles.Load(offset + 60u)));
    hit.Emission = moving ? asfloat(MovingTraceOpacity.Load3(faceAddress + 32u)) :
        asfloat(TraceTriangles.Load3(offset + 64u));
    return hit;
}

// A lane sees only a few emitters even when the probe volume contains many.
// Group the cheap sphere tests so neighbouring lanes enter the expensive
// visibility traversal together, even if they hit different light volumes.
uint GatherLights(float3 surfacePosition, uint first, uint end)
{
    uint mask = 0u;
    [loop] for (uint i = first; i < end; ++i)
    {
        const float4 source = LoadLocalLightPositionAndRange(GILocalLights, i);
        const float3 delta = source.xyz - surfacePosition;
        if (dot(delta, delta) < source.w * source.w)
            mask |= 1u << (i - first);
    }
    return mask;
}

void ShadeDiffuseHit(float3 surfacePosition, DiffuseGIHitMaterial hit, inout DiffuseGIRaySample sample, bool compact)
{
    const float3 normal = hit.Normal;
    const float3 response = hit.Albedo * (1.0f / 3.14159265f);
    float3 incident = 0.0f;
    const float sunCosine = saturate(dot(normal, SunDirection.xyz));
    [branch] if (SunDirection.w > 0.0f && SunRadiance.w > 0.0f && sunCosine > 0.0f)
    {
        if (VisibleToLight(surfacePosition, normal, SunDirection.xyz, TraceDistanceAndBias.x))
            incident = SunRadiance.rgb * (SunRadiance.w * sunCosine);
    }
    sample.Base = min(response * incident + hit.Emission * (1.0f + TraceDistanceAndBias.w), 65504.0f);
    // Keep the reference kernel's linear enumeration independent of the mask.
    // Consume every batch in ascending order, including an incomplete last one.
    const uint batchSize = compact ? 32u : 1u;
    [loop] for (uint first = 0u; first < TraceCounts.x; first += batchSize)
    {
        uint candidates = compact ? GatherLights(surfacePosition, first, min(first + batchSize, TraceCounts.x)) : 1u;
        [loop] while (candidates != 0u)
        {
            const uint i = first + firstbitlow(candidates);
            candidates &= candidates - 1u;
            const float4 source = LoadLocalLightPositionAndRange(GILocalLights, i);
            const float3 offsetToLight = source.xyz - surfacePosition;
            const float distanceSquared = dot(offsetToLight, offsetToLight);
            const float rangeSquared = source.w * source.w;
            if (!compact && distanceSquared >= rangeSquared)
                continue;
            const PackedLocalLight light = LoadLocalLight(GILocalLights, i, source);
            const float range = saturate(1.0f - distanceSquared / rangeSquared);
            const float lineLength = max(light.ConeAndType.y - 1,0);
            const uint taps = lineLength > 0 ? 3u : 1u;
            float3 extent = 0;
            [branch] if (lineLength > 0)
                extent = StripSampleExtent(light.DirectionAndOuterCosine.xyz, lineLength, light.ConeAndType.w);
            float3 contribution = 0;
            [loop] for (uint node=0; node<taps; ++node)
            {
                const float4 samplePoint = taps == 1u ? float4(0,0,0,1) :
                    StripOffset(extent, node);
                const float3 sampleOffset = offsetToLight + samplePoint.xyz;
                const float nodeDistance2 = dot(sampleOffset,sampleOffset);
                const float distance = sqrt(nodeDistance2);
                const float3 toLight = sampleOffset / max(distance, 1e-5f);
                const float emitter = light.ConeAndType.z;
                const float horizon = DiskIrradianceCosine(dot(normal, toLight), saturate(emitter / max(distance, 1e-5f)));
                float weight = horizon * range * range / max(nodeDistance2, max(0.05f, emitter*emitter));
                const float4 cone = light.DirectionAndOuterCosine;
                if (light.ConeAndType.y != 0.0f)
                {
                    const float t = saturate((dot(-toLight, cone.xyz) - cone.w) /
                                              max(light.ConeAndType.x - cone.w, 1e-4f));
                    weight *= t * t * (3.0f - 2.0f * t);
                }
                const float3 energy = response * light.ColorAndIntensity.rgb * (light.ColorAndIntensity.w * weight * samplePoint.w);
                [branch] if (any(energy > 0.0f))
                {
                    if (VisibleToLight(surfacePosition, normal, toLight, distance))
                        contribution += energy;
                }
            }
            if (any(contribution > 0.0f))
            {
                const float3 limited = min(contribution, 65504.0f);
                const uint slot = asuint(light.ConeAndType.w) & 127u;
                const uint bits = 1u << (slot >> 2);
                switch (slot & 3u)
                {
                case 0u:
                    sample.Local[0] += limited;
                    sample.Contributors[0] |= bits;
                    break;
                case 1u:
                    sample.Local[1] += limited;
                    sample.Contributors[1] |= bits;
                    break;
                case 2u:
                    sample.Local[2] += limited;
                    sample.Contributors[2] |= bits;
                    break;
                case 3u:
                    sample.Local[3] += limited;
                    sample.Contributors[3] |= bits;
                    break;
                }
            }
        }
    }
    float3 localSum = 0.0f;
    [unroll]
    for (uint group = 0u; group < LocalGroups; ++group)
        localSum += sample.Local[group];
    const float3 scale = min(1.0f, max(0.0f, 65504.0f - sample.Base) / max(localSum, 1e-8f));
    [unroll]
    for (uint local = 0u; local < LocalGroups; ++local)
    {
        sample.Local[local] *= scale;
        if (!any(sample.Local[local] > 0.0f))
            sample.Contributors[local] = 0u;
    }
}

static const uint RaysPerProbe = 96u;
static const uint SecondaryStride = 4u;
static const uint SecondaryRayBytes = 12u;
static const uint SecondaryOnlyProbe = 0x40000000u;
static const uint LanesPerProbe = 32u;
static const uint BackFaceBit = 0x80000000u;
static const uint SkyMissBit = 1u; // Lowest distance mantissa bit, cleared before reading the distance.
static const uint RayBackFace = 16u;
static const uint RaySkyMiss = 32u;
groupshared float4 RayRadianceAndDistance[RaysPerProbe];
groupshared float3 RayLocal[LocalGroups * RaysPerProbe];
groupshared uint RayContributors[LocalGroups * RaysPerProbe];
groupshared float3 RayDirection[RaysPerProbe];
groupshared uint RayBinAndFacing[RaysPerProbe];
groupshared float3 RaySecondary[RaysPerProbe / SecondaryStride];

float3 SampleDirection(uint ray, uint rays)
{
    const float z = 1.0f - (float(ray) + 0.5f) * 2.0f / float(rays);
    const float radius = sqrt(max(0.0f, 1.0f - z * z));
    const float angle = float(ray) * 2.39996323f;
    return float3(cos(angle) * radius, sin(angle) * radius, z);
}

float3 ProbeCenter(uint update)
{
    const uint3 cell = DiffuseGIProbeCell(update & 0xffffu, ProbeGridAndNodes.xyz);
    return ProbeOriginSpacing.xyz + float3(cell) * ProbeOriginSpacing.w;
}

uint RayAddress(uint probe, uint ray)
{
    return (ray * TraceBatch.x + probe) * RayBytes;
}

uint SelectSecondaryRay(uint index)
{
    // Retain one primary direction per four-ray stratum, with a varied azimuth.
    return index * SecondaryStride + ((index ^ (index >> 2u) ^ (index >> 4u)) & (SecondaryStride - 1u));
}

uint SecondaryRayAddress(uint probe, uint index, uint rays)
{
    return TraceBatch.x * rays * RayBytes + (index * TraceBatch.x + probe) * SecondaryRayBytes;
}

float3 SampleSecondaryDirection(float3 normal, uint index, uint count)
{
    const float radius = sqrt((float(index) + 0.5f) / float(count));
    const float angle = float(index) * 2.39996323f;
    const float3 axis = abs(normal.z) < 0.99f ? float3(0, 0, 1) : float3(0, 1, 0);
    const float3 tangent = normalize(cross(axis, normal));
    const float3 bitangent = cross(normal, tangent);
    return radius * (cos(angle) * tangent + sin(angle) * bitangent) + sqrt(1.0f - radius * radius) * normal;
}

float3 TraceSecondarySample(float3 surfacePosition, DiffuseGIHitMaterial primary, float primaryDistance,
    uint index, uint count, bool compact)
{
    const float range = TraceDistanceAndBias.z;
    if (primaryDistance >= range || !any(primary.Albedo > 0.0f))
        return 0.0f;
    const float3 direction = SampleSecondaryDirection(primary.Normal, index, count);
    const float3 origin = surfacePosition + primary.Normal * TraceDistanceAndBias.y;
    const bool traceSky = SkyZenith.w > 0.0f && direction.z > 0.0f;
    // A wall outside the nearby bounce range can still block the sky.
    float distance = traceSky ? TraceDistanceAndBias.x : range;
    uint faceAddress;
    const uint triangleIndex = TraceScene(origin, direction, false, distance, faceAddress);
    const float edge = 0.7f * range;
    const float primarySupport = 1.0f - smoothstep(edge, range, primaryDistance);
    if (triangleIndex == NoTriangle && traceSky)
        return lerp(SkyHorizon.rgb, SkyZenith.rgb, direction.z) * primary.Albedo * primarySupport;
    if (distance >= range)
        return 0.0f;
    const DiffuseGIHitMaterial hit = LoadDiffuseHit(triangleIndex, faceAddress, direction);
    if (!any(hit.Normal))
        return 0.0f;
    DiffuseGIRaySample sample = (DiffuseGIRaySample)0;
    ShadeDiffuseHit(origin + direction * distance, hit, sample, compact);
    float3 radiance = sample.Base;
    [unroll]
    for (uint group = 0u; group < LocalGroups; ++group)
        radiance += sample.Local[group];
    const float support = primarySupport * (1.0f - smoothstep(edge, range, distance));
    // For cosine-weighted hemisphere samples the Lambertian BRDF and the
    // sampling PDF cancel, leaving one RGB albedo multiplier at this vertex.
    return min(radiance, 65504.0f) * primary.Albedo * support;
}

void TracePrimarySample(uint probe, float3 origin, uint ray, uint rays, bool secondaryOnly, bool compact)
{
    const uint secondary = ray / SecondaryStride;
    const uint secondaryCount = rays / SecondaryStride;
    const bool traceSecondary = TraceDistanceAndBias.z > 0.0f && secondary < secondaryCount && ray == SelectSecondaryRay(secondary);
    if (secondaryOnly && !traceSecondary)
        return;
    const float3 direction = SampleDirection(ray, rays);
    float distance = TraceDistanceAndBias.x;
    uint faceAddress;
    const uint triangleIndex = TraceScene(origin, direction, false, distance, faceAddress);
    const DiffuseGIHitMaterial hit = LoadDiffuseHit(triangleIndex, faceAddress, direction);
    const float3 surfacePosition = origin + direction * distance;
    if (traceSecondary)
        RayOutput.Store3(SecondaryRayAddress(probe, secondary, rays),
            asuint(TraceSecondarySample(surfacePosition, hit, distance, secondary, secondaryCount, compact)));
    if (secondaryOnly)
        return;
    const uint address = RayAddress(probe, ray);
    DiffuseGIRaySample sample = (DiffuseGIRaySample)0;
    if (any(hit.Normal))
        ShadeDiffuseHit(surfacePosition, hit, sample, compact);
    distance = min(distance, ProbeOriginSpacing.w * 3.0f);
    sample.DistanceAndFlags = (asuint(distance) & ~SkyMissBit) |
        (hit.BackFace ? BackFaceBit : 0u) | (triangleIndex == NoTriangle ? SkyMissBit : 0u);
    RayOutput.Store4(address, uint4(asuint(sample.Base), sample.DistanceAndFlags));
    [unroll]
    for (uint group = 0u; group < LocalGroups; ++group)
        RayOutput.Store4(address + (1u + group) * 16u, uint4(asuint(sample.Local[group]), sample.Contributors[group]));
}

[numthreads(32, 1, 1)]
void CSMain(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    const uint rays = min(TraceCounts.y, RaysPerProbe);
    const uint lanes = TraceBatch.y;
    if (lane >= lanes) return;
    const uint index = group.x * lanes + lane;
    if (index >= TraceBatch.x * rays) return;

    // Narrow groups walk one direction across neighbouring probes. Large
    // updates retain paired directions. Scratch and reduction are indexed
    // by the original ray number, independent of issue order.
    const uint shift = lanes == 4u ? 0u : 1u;
    const uint column = index >> shift;
    uint direction = ((column / TraceBatch.x) << shift) | (index & shift);
    uint probe = column % TraceBatch.x;
    if (shift != 0u && (rays & 1u) && index >= (rays - 1u) * TraceBatch.x)
    {
        direction = rays - 1u;
        probe = index - direction * TraceBatch.x;
    }
    const uint ray = ProbeUpdates.Load((TraceBatch.x + direction) * 4u);
    const uint update = ProbeUpdates.Load(probe * 4u);
    TracePrimarySample(probe, ProbeCenter(update), ray, rays, (update & SecondaryOnlyProbe) != 0u, true);
}

// Keep the former one-group-per-probe traversal as a GPU reference for the split pass.
[numthreads(32, 1, 1)]
void CSReference(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    const uint rays = min(TraceCounts.y, RaysPerProbe);
    const uint update = ProbeUpdates.Load(group.x * 4u);
    const float3 origin = ProbeCenter(update);
    [loop]
    for (uint ray = lane; ray < rays; ray += LanesPerProbe)
        TracePrimarySample(group.x, origin, ray, rays, (update & SecondaryOnlyProbe) != 0u, false);
}

void StoreRadianceEndpoints(uint current, uint previous, float3 value, bool blend, float oldBlend)
{
    if (blend)
    {
        float3 start = asfloat(ProbeOutput.Load3(current));
        if (oldBlend < 1.0f)
            start = lerp(asfloat(ProbeOutput.Load3(previous)), start, oldBlend);
        ProbeOutput.Store3(previous, asuint(start));
    }
    ProbeOutput.Store3(current, asuint(value));
}

[numthreads(32, 1, 1)]
void CSReduce(uint3 group : SV_GroupID, uint lane : SV_GroupIndex)
{
    const uint update = ProbeUpdates.Load(group.x * 4u);
    const bool secondaryOnly = (update & SecondaryOnlyProbe) != 0u;
    const uint rays = min(TraceCounts.y, RaysPerProbe);
    const uint secondaryCount = rays / SecondaryStride;
    if (TraceDistanceAndBias.z > 0.0f && lane < secondaryCount)
        RaySecondary[lane] = asfloat(RayInput.Load3(SecondaryRayAddress(group.x, lane, rays)));
    [loop]
    for (uint ray = lane; ray < rays; ray += LanesPerProbe)
    {
        if (secondaryOnly && (ray != SelectSecondaryRay(ray / SecondaryStride)))
            continue;
        const uint address = RayAddress(group.x, ray);
        const float3 direction = SampleDirection(ray, rays);
        RayDirection[ray] = direction;
        if (secondaryOnly)
            continue;
        const uint4 result = RayInput.Load4(address);
        RayRadianceAndDistance[ray] = asfloat(uint4(result.xyz, result.w & ~(BackFaceBit | SkyMissBit)));
        RayBinAndFacing[ray] = DiffuseGIDirectionBin(direction) |
            ((result.w & BackFaceBit) != 0u ? RayBackFace : 0u) | ((result.w & SkyMissBit) != 0u ? RaySkyMiss : 0u);
        [unroll]
        for (uint local = 0u; local < LocalGroups; ++local)
        {
            const uint4 contribution = RayInput.Load4(address + (1u + local) * 16u);
            RayLocal[local * RaysPerProbe + ray] = asfloat(contribution.xyz);
            RayContributors[local * RaysPerProbe + ray] = contribution.w;
        }
    }
    GroupMemoryBarrierWithGroupSync();

    const uint3 cell = DiffuseGIProbeCell(update & 0xffffu, ProbeGridAndNodes.xyz);
    const uint probe = DiffuseGIPhysicalProbe(cell, ProbeGridAndNodes.xyz, TraceBatch.yzw);
    const uint outputOffset = probe * TraceCounts.z;
    const bool blend = (update & 0x80000000u) != 0u;
    const float oldBlend = smoothstep(0.0f, 1.0f, float((update >> 16u) & 255u) / 255.0f);
    const uint visibilityHistory = outputOffset + DiffuseGIVisibilityHistory(TraceCounts.z);
    if (lane < DirectionalLobes && TraceDistanceAndBias.z > 0.0f)
    {
        const uint axis = lane / 2u;
        const float side = (lane & 1u) == 0u ? 1.0f : -1.0f;
        float3 second = 0.0f;
        float secondaryCosineSum = 0.0f;
        [loop]
        for (uint index = 0u; index < secondaryCount; ++index)
        {
            const float cosine = max(side * RayDirection[SelectSecondaryRay(index)][axis], 0.0f);
            second += cosine * RaySecondary[index];
            secondaryCosineSum += cosine;
        }
        // Include zeros from misses and rejected paths in the angular normalization.
        const uint bounce = outputOffset + DiffuseGISecondaryAddress(TraceCounts.z, lane);
        const float3 value = second / max(secondaryCosineSum, 1e-8f);
        const bool blendBounce = (update & 0x20000000u) != 0u;
        // Secondary-only updates can land mid-blend. A cold lobe never reads
        // the previous occupant of a recycled slot.
        if (!blendBounce) ProbeOutput.Store3(bounce - 72u, asuint(value));
        StoreRadianceEndpoints(bounce, bounce - 72u, value, blendBounce, oldBlend);
    }
    if (secondaryOnly)
        return;
    if (lane < DirectionalLobes)
    {
        float3 baseRadiance = 0.0f;
        float3 localRadiance[LocalGroups];
        [unroll]
        for (uint local = 0u; local < LocalGroups; ++local)
            localRadiance[local] = 0.0f;
        float sky = 0.0f, cosineSum = 0.0f;
        uint backFaces = 0;
        const uint axis = lane / 2u;
        const float side = (lane & 1u) == 0u ? 1.0f : -1.0f;
        [loop]
        for (uint ray = 0; ray < rays; ++ray)
        {
            const float cosine = max(side * RayDirection[ray][axis], 0.0f);
            baseRadiance += cosine * RayRadianceAndDistance[ray].rgb;
            [unroll]
            for (uint local = 0u; local < LocalGroups; ++local)
                localRadiance[local] += cosine * RayLocal[local * RaysPerProbe + ray];
            backFaces += (RayBinAndFacing[ray] & RayBackFace) != 0u ? 1u : 0u;
            // A far wall or a high canopy is still an occluder. Use the full
            // room-scale ray already traced, fading toward the sky beyond it.
            // The scheduler separately refreshes the outer band without cuts.
            const float hitInCells = RayRadianceAndDistance[ray].w / ProbeOriginSpacing.w;
            const float skyReached = (RayBinAndFacing[ray] & RaySkyMiss) != 0u ? 1.0f : smoothstep(4.0f, 6.0f, hitInCells);
            sky += cosine * skyReached;
            cosineSum += cosine;
        }
        const float validity = backFaces * 3u > rays * 2u ? 0.0f : 1.0f;
        if (blend)
        {
            if (lane == 0u)
            {
                float lastValidity = asfloat(ProbeOutput.Load(outputOffset + 12u));
                if (oldBlend < 1.0f)
                    lastValidity = lerp(asfloat(ProbeOutput.Load(visibilityHistory + 128u)), lastValidity, oldBlend);
                ProbeOutput.Store(visibilityHistory + 128u, asuint(lastValidity));
            }
            const uint historyAddress = outputOffset + DiffuseGIHistoryAddress(lane);
            float4 previous = asfloat(uint4(ProbeOutput.Load3(outputOffset + lane * 16u),
                ProbeOutput.Load(outputOffset + DiffuseGISkyAddress(lane))));
            if (oldBlend < 1.0f)
            {
                const float4 start = asfloat(uint4(ProbeOutput.Load2(historyAddress), ProbeOutput.Load2(historyAddress + 16u)));
                previous = lerp(start, previous, oldBlend);
            }
            ProbeOutput.Store2(historyAddress, asuint(previous.xy));
            ProbeOutput.Store2(historyAddress + 16u, asuint(previous.zw));
        }
        const float normalization = 4.0f / float(rays);
        const float3 base = baseRadiance * normalization;
        StoreRadianceEndpoints(outputOffset + BaseRadianceAddress(lane, 0u),
            outputOffset + BaseRadianceAddress(lane, 1u), base, blend, oldBlend);
        float3 combined = base;
        [unroll]
        for (uint band = 0u; band < LocalGroups; ++band)
        {
            const float3 contribution = localRadiance[band] * normalization;
            StoreRadianceEndpoints(outputOffset + LocalRadianceAddress(band, lane, 0u),
                outputOffset + LocalRadianceAddress(band, lane, 1u), contribution, blend, oldBlend);
            combined += contribution;
        }
        ProbeOutput.Store4(outputOffset + lane * 16u, asuint(float4(combined, validity)));
        // Positive and negative visibility share .zw of each of the first three moment records.
        ProbeOutput.Store(outputOffset + DiffuseGISkyAddress(lane),
            asuint(cosineSum > 0.0f ? sky / cosineSum : 1.0f));
    }
    else if (lane < 22u)
    {
        float3 sum = 0.0f;
        [loop]
        for (uint ray = 0; ray < rays; ++ray)
            if ((RayBinAndFacing[ray] & 15u) == lane - 6u)
            {
                const float distance = RayRadianceAndDistance[ray].w;
                sum += float3(distance, distance * distance, 1.0f);
            }
        const float far = ProbeOriginSpacing.w * 3.0f;
        const float2 average = sum.z > 0.0f ? sum.xy / sum.z : float2(far, far * far);
        if (blend)
        {
            const uint old = visibilityHistory + 8u * (lane - 6u);
            float2 endpoint = asfloat(ProbeOutput.Load2(outputOffset + lane * 16u));
            if (oldBlend < 1.0f)
                endpoint = lerp(asfloat(ProbeOutput.Load2(old)), endpoint, oldBlend);
            ProbeOutput.Store2(old, asuint(endpoint));
        }
        ProbeOutput.Store2(outputOffset + lane * 16u, asuint(average));
    }
    else if (lane < 22u + LocalGroups)
    {
        const uint local = lane - 22u;
        const uint current = outputOffset + ContributorsAddress(local, 0u);
        const uint previous = outputOffset + ContributorsAddress(local, 1u);
        if (blend)
        {
            uint contributing = oldBlend > 0.0f ? ProbeOutput.Load(current) : 0u;
            if (oldBlend < 1.0f)
                contributing |= ProbeOutput.Load(previous);
            ProbeOutput.Store(previous, contributing);
        }
        uint contributing = 0u;
        [loop]
        for (uint ray = 0u; ray < rays; ++ray)
            contributing |= RayContributors[local * RaysPerProbe + ray];
        ProbeOutput.Store(current, contributing);
    }
}

void RemoveLocalContributions(uint probe, uint endpoint)
{
    uint clearedGroups = 0u;
    [unroll]
    for (uint local = 0u; local < LocalGroups; ++local)
    {
        const uint address = probe + ContributorsAddress(local, endpoint);
        if ((ProbeOutput.Load(address) & RemovedLocalLights[local]) != 0u)
        {
            ProbeOutput.Store(address, 0u);
            clearedGroups |= 1u << local;
        }
    }
    if (clearedGroups == 0u)
        return;

    [unroll]
    for (uint lobe = 0u; lobe < DirectionalLobes; ++lobe)
    {
        float3 combined = asfloat(ProbeOutput.Load3(probe + BaseRadianceAddress(lobe, endpoint)));
        [unroll]
        for (uint group = 0u; group < LocalGroups; ++group)
        {
            const uint address = probe + LocalRadianceAddress(group, lobe, endpoint);
            if ((clearedGroups & (1u << group)) != 0u)
                ProbeOutput.Store3(address, uint3(0u, 0u, 0u));
            else
                combined += asfloat(ProbeOutput.Load3(address));
        }
        if (endpoint == 0u)
            ProbeOutput.Store3(probe + lobe * 16u, asuint(combined));
        else
        {
            const uint address = probe + DiffuseGIHistoryAddress(lobe);
            ProbeOutput.Store2(address, asuint(combined.xy));
            ProbeOutput.Store(address + 16u, asuint(combined.z));
        }
    }
}

[numthreads(32, 1, 1)]
void CSInvalidateLocal(uint3 thread : SV_DispatchThreadID)
{
    if (thread.x >= LocalProbeLayout.x)
        return;
    const uint entry = LocalInvalidations.Load(thread.x * 4u);
    const uint probe = (entry & 0xffffu) * LocalProbeLayout.y;
    RemoveLocalContributions(probe, 0u);
    if ((entry & 0x80000000u) != 0u)
        RemoveLocalContributions(probe, 1u);
}

// Resolve the directional radiance, visibility history and secondary contribution
// once per physical probe. The camera sees a read-only record. Neither residency
// transitions nor the next frame's history are written into this representation.
ByteAddressBuffer ProbeHistory : register(t12);
RWByteAddressBuffer ShadingCache : register(u2);

[numthreads(64,1,1)]
void CSPrepareShading(uint3 thread : SV_DispatchThreadID)
{
    const uint count = ProbeGridAndNodes.x * ProbeGridAndNodes.y * ProbeGridAndNodes.z;
    const uint slot = thread.x;
    if (slot >= count) return;
    const uint bytes = TraceCounts.z;
    const uint address = slot * bytes;
    const uint dest = slot * 256u;
    const uint status = ProbeHistory.Load(count * bytes + slot * 4u);
    const float radiance = (status & 1u) ? float((status >> 16u) & 255u)/255.f : 0;
    const float skyAge = (status & 2u) ? float((status >> 8u) & 255u)/255.f : 0;
    // Occluded rooms approach zero *linear* energy. Use smaller steps near
    // black to avoid a visible final jump after the display transfer curve.
    const float sky = skyAge * (2.0f - skyAge);
    if (radiance == 0 && sky == 0)
    {
        ShadingCache.Store4(dest+240u, uint4(0,0,0,0));
        return;
    }
    const float secondary = smoothstep(0.f, 1.f, float((status >> 2u) & 63u)/63.f);
    const float blend = smoothstep(0.f, 1.f, float(status >> 24u)/255.f);
    const uint former = address + DiffuseGIVisibilityHistory(bytes);
    float valid = asfloat(ProbeHistory.Load(address + 12u));
    if (blend < 1) valid = lerp(asfloat(ProbeHistory.Load(former + 128u)), valid, blend);
    ShadingCache.Store4(dest+240u, asuint(float4(valid, radiance, sky, 0)));
    [unroll] for (uint k = 0; k < 6; ++k)
    {
        float4 lobe = float4(asfloat(ProbeHistory.Load3(address + 16u*k)),
            asfloat(ProbeHistory.Load(address + DiffuseGISkyAddress(k))));
        if (blend < 1)
        {
            const uint old = address + DiffuseGIHistoryAddress(k);
            const float4 a = asfloat(uint4(ProbeHistory.Load2(old), ProbeHistory.Load2(old + 16u)));
            lobe = lerp(a, lobe, blend);
        }
        if (secondary > 0 && radiance > 0)
        {
            uint now = address + DiffuseGISecondaryAddress(bytes,k);
            float3 bounced = asfloat(ProbeHistory.Load3(now));
            if (blend < 1) bounced = lerp(asfloat(ProbeHistory.Load3(now-72u)),bounced,blend);
            lobe.rgb += secondary*bounced;
        }
        ShadingCache.Store4(dest + k*16u, asuint(lobe));
    }
    [unroll] for (uint i = 0; i < 16; ++i)
    {
        float2 moments = asfloat(ProbeHistory.Load2(address+(6u+i)*16u));
        if (blend < 1) moments = lerp(asfloat(ProbeHistory.Load2(former+8u*i)),moments,blend);
        // Convert only the disposable shading copy. Dividing by probe spacing
        // keeps the half-precision mean and inverse deviation within range.
        const float spacing = ProbeOriginSpacing.w;
        const float variance = max(moments.y - moments.x*moments.x, 1e-5f*spacing*spacing);
        const uint packed = f32tof16(min(4.0f, moments.x / spacing) + .04f) |
            (f32tof16(spacing * rsqrt(variance)) << 16u);
        const uint x = i & 3u, y = i >> 2u;
        // A seam reflects the other axis. At a corner both axes fold.
        ShadingCache.Store(dest+96u+4u*((y+1u)*6u+x+1u),packed);
        const bool side = x == 0u || x == 3u;
        const bool cap = y == 0u || y == 3u;
        if (side)
            ShadingCache.Store(dest+96u+4u*((4u-y)*6u+(x==0u ? 0u : 5u)),packed);
        if (cap)
            ShadingCache.Store(dest+96u+4u*((y==0u ? 0u : 30u)+4u-x),packed);
        if (side && cap)
            ShadingCache.Store(dest+96u+4u*((y==0u ? 30u : 0u)+(x==0u ? 5u : 0u)),packed);
    }
}
