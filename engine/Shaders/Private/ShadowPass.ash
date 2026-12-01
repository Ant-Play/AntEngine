#include "MeshUniforms.ash"

float4 VSMain(float3 position : POSITION) : SV_POSITION
{
    return mul(mul(float4(position, 1.0f), LocalToWorld), ViewProjection);
}
