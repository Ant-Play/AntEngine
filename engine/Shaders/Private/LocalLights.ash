#ifndef ANT_LOCAL_LIGHTS_INCLUDED
#define ANT_LOCAL_LIGHTS_INCLUDED

// Mean positive N.L over the projected luminous disk, using a tangent-plane
// approximation only in the horizon band. Outside it a point and a disk have
// the same normalized Lambert response. Match both direct and bounced light.
float DiskIrradianceCosine(float cosine, float angularRadius)
{
    [branch] if (abs(cosine) >= angularRadius || angularRadius < 1e-5f)
        return saturate(cosine);
    const float h = clamp(cosine / angularRadius, -1.0f, 1.0f);
    const float chord = sqrt(saturate(1.0f - h*h));
    const float area = acos(-h) + h * chord;
    return saturate((cosine * area + (2.0f / 3.0f) * angularRadius * chord * chord * chord) / 3.14159265f);
}

// Rotate the basis in the emission plane with the luminaire. The two outer
// Gauss-Legendre samples lie at +/- sqrt(3/5) of the half length.
float3 StripSampleExtent(float3 axis, float lengthMetres, float roll)
{
    const float3 basis = abs(axis.x) < .95f ? float3(1,0,0) : float3(0,1,0);
    const float3 u = normalize(basis-axis*dot(axis,basis));
    // GI carries a contributor slot in these bits. Decode the same angle on both paths.
    const float phase = asfloat(asuint(roll) & ~127u);
    float sine, cosine;
    sincos(phase, sine, cosine);
    return (u*cosine + cross(axis,u)*sine)*(.3872983346f*lengthMetres);
}

float4 StripOffset(float3 extent, uint node)
{
    return float4(extent*(float(node)-1), node == 1u ? .4444444444f : .2777777778f);
}

struct PackedLocalLight
{
    float4 PositionAndRange;
    float4 ColorAndIntensity;
    float4 DirectionAndOuterCosine;
    float4 ConeAndType;
};

float4 LoadLocalLightPositionAndRange(ByteAddressBuffer lights, uint index)
{
    return asfloat(lights.Load4(index * 64u));
}

PackedLocalLight LoadLocalLight(ByteAddressBuffer lights, uint index, float4 positionAndRange)
{
    const uint address = index * 64u;
    PackedLocalLight light;
    light.PositionAndRange = positionAndRange;
    light.ColorAndIntensity = asfloat(lights.Load4(address + 16u));
    light.DirectionAndOuterCosine = asfloat(lights.Load4(address + 32u));
    light.ConeAndType = asfloat(lights.Load4(address + 48u));
    return light;
}

PackedLocalLight LoadLocalLight(ByteAddressBuffer lights, uint index)
{
    return LoadLocalLight(lights, index, LoadLocalLightPositionAndRange(lights, index));
}

#endif
