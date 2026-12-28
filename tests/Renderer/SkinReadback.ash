// Exercise the same skinning function as the base and depth passes.
#define ANT_SKINNED_MESH 1
#include "../../engine/Shaders/Private/Skinning.ash"
ByteAddressBuffer Vertices : register(t0);
RWByteAddressBuffer Deformed : register(u0);
[numthreads(64,1,1)]
void Main(uint3 index : SV_DispatchThreadID)
{
    const uint p=index.x*48;
    const float3 position=asfloat(Vertices.Load3(p));
    const uint4 joints=Vertices.Load4(p+16);
    const float4 weights=asfloat(Vertices.Load4(p+32));
    Deformed.Store3(index.x*12,asuint(SkinPosition(position,joints,weights)));
}
