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

struct ShadowAlphaInput
{
    float4 Position : SV_POSITION;
    float2 UV : TEXCOORD0;
};

#if ANT_SKINNED_MESH
ShadowAlphaInput VSAlpha(float3 position : POSITION, float2 uv : TEXCOORD0,
    uint4 joints : BLENDINDICES, float4 weights : BLENDWEIGHT)
{
    ShadowAlphaInput output;
    output.Position = VSMain(position, joints, weights);
    output.UV = uv;
    return output;
}
#else
ShadowAlphaInput VSAlpha(float3 position : POSITION, float2 uv : TEXCOORD0)
{
    ShadowAlphaInput output;
    output.Position = mul(BendFoliage(mul(float4(position, 1.0f), LocalToWorld), uv), ViewProjection);
    output.UV = uv;
    return output;
}
#endif

Texture2D<float4> ShadowAlphaTexture : register(t0);
SamplerState ShadowAlphaSampler : register(s0);
#if ANT_VIRTUAL_TEXTURE
Texture2D<float4> ShadowVirtualAtlas : register(t10);
ByteAddressBuffer ShadowVirtualTable : register(t11);
RWByteAddressBuffer ShadowVirtualFeedback : register(u2);
#include "VirtualTexture.ash"
#endif

void PSAlpha(ShadowAlphaInput input)
{
#if ANT_VIRTUAL_TEXTURE
    const float alpha = SampleVirtualTexture(ShadowVirtualAtlas, ShadowVirtualTable, ShadowVirtualFeedback,
        ShadowAlphaTexture, ShadowAlphaSampler, input.UV, input.Position, 4u).a;
#else
    const float alpha = ShadowAlphaTexture.Sample(ShadowAlphaSampler, input.UV).a;
#endif
    clip(MaterialBaseColor.a * alpha - MaterialEmissive.w);
}

#if ANT_VIRTUAL_TEXTURE
void PSCameraAlpha(ShadowAlphaInput input)
{
    // Coverage must match the BasePass sampling footprint. Only the BasePass
    // reports camera VT feedback and only light-space passes report shadow feedback.
    const float alpha = SampleVirtualTexture(ShadowVirtualAtlas, ShadowVirtualTable, ShadowVirtualFeedback,
        ShadowAlphaTexture, ShadowAlphaSampler, input.UV, input.Position, 0u, false).a;
    clip(MaterialBaseColor.a * alpha - MaterialEmissive.w);
}
#endif

void PSConstant()
{
    clip(MaterialBaseColor.a - MaterialEmissive.w);
}
