cbuffer MeshPrimitiveUniformData : register(b0)
{
    row_major float4x4 LocalToWorld;
    row_major float4x4 NormalToWorld;
    row_major float4x4 PreviousLocalToWorld;
    float4 BoundsOrigin;
    float4 BoundsExtent;
    float4 BoundsRadiusAndPadding; // radius, fibre anisotropy, optical iris depth, portrait response
    float4 MaterialBaseColor;
    uint4 PrimitiveIds;
    float4 MaterialParameters;
    float4 MaterialEmissive;
    float4 MaterialSpecular;
    float4 MaterialClearcoat;
    float4 MaterialTransmission; // metres, IOR, ripple amplitude, vapour density
};

cbuffer MeshViewUniformData : register(b1)
{
    row_major float4x4 View;
    row_major float4x4 Projection;
    row_major float4x4 ViewProjection;
    row_major float4x4 PreviousViewProjection;
    float4 CameraWorldPosition;
    float4 ViewportSize;
    float4 TemporalJitter;
};

#include "Foliage.ash"

// Shared by masked camera depth and the colour pass. Cached light-space views
// have zero travel, so fine motion stays inside the footprint of the soft shadow.
// Vegetation uses a two-sided cutout with wrapped diffuse and UV.v = 1 at the stem
// in the exported glTF. Solid branches and all skinned sections are rigid here.
float4 BendFoliage(float4 world, float2 uv)
{
#if !ANT_SKINNED_MESH
    [branch] if (MaterialEmissive.w >= 0 && MaterialClearcoat.z > 0 && BoundsRadiusAndPadding.w <= 0)
        return ApplyFoliageBend(world, uv, float3(TemporalJitter.zw, ViewportSize.z));
#endif
    return world;
}
