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
    float4 MaterialParameters;
    float4 MaterialEmissive;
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
