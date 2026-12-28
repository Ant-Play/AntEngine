#include "InteractionReticleVaryings.ash"

ReticleVaryings VSMain(uint vertex : SV_VertexID)
{
    ReticleVaryings output;
    output.UV = float2((vertex << 1) & 2, vertex & 2);
    output.Position = float4(output.UV * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return output;
}
