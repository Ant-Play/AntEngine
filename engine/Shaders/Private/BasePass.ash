cbuffer MeshPrimitiveUniformData : register(b0)
{
    row_major float4x4 LocalToWorld;
    row_major float4x4 NormalToWorld;
    row_major float4x4 PreviousLocalToWorld;
    float4 BoundsOrigin;
    float4 BoundsExtent;
    float4 BoundsRadiusAndPadding;
    float4 MaterialBaseColor;
    uint4 PrimitiveIds;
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

cbuffer ForwardLightUniformData : register(b2)
{
    float4 LightDirectionAndEnabled;
    float4 LightColorAndIntensity;
};

#if ANT_TEXTURED_BASE_COLOR
Texture2D<float4> AlbedoTexture : register(t0);
SamplerState AlbedoSampler : register(s0);
#endif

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
};

PSInput VSMain(VSInput input)
{
    PSInput output;
    output.Position = mul(mul(float4(input.Position, 1.0f), LocalToWorld), ViewProjection);
    output.UV = input.UV;
    output.Normal = normalize(mul(float4(input.Normal, 0.0f), NormalToWorld).xyz);
    return output;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    float4 baseColor = MaterialBaseColor;
#if ANT_TEXTURED_BASE_COLOR
    baseColor *= AlbedoTexture.Sample(AlbedoSampler, input.UV);
#endif
    if (LightDirectionAndEnabled.w > 0.0f)
    {
        const float lightAmount =
            saturate(dot(normalize(input.Normal), normalize(LightDirectionAndEnabled.xyz)));
        baseColor.rgb *= LightColorAndIntensity.rgb * LightColorAndIntensity.a * lightAmount;
    }
    return baseColor;
}
