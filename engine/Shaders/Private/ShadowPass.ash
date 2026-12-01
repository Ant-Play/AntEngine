#include "MeshUniforms.ash"
#include "Skinning.ash"

#if ANT_SKINNED_MESH
float4 VSMain(float3 position : POSITION, uint4 joints : BLENDINDICES,
              float4 weights : BLENDWEIGHT) : SV_POSITION
{
    return mul(mul(float4(SkinPosition(position, joints, weights), 1.0f), LocalToWorld), ViewProjection);
}
#else
float4 VSMain(float3 position : POSITION) : SV_POSITION
{
    return mul(mul(float4(position, 1.0f), LocalToWorld), ViewProjection);
}
#endif
