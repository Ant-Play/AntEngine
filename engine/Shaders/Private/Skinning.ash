#if ANT_SKINNED_MESH
cbuffer SkinPalette : register(b3)
{
    row_major float4x4 SkinMatrix[64];
    row_major float4x4 SkinNormalMatrix[64];
};

float3 SkinPosition(float3 vertex, uint4 joints, float4 weights)
{
    float3 result = 0.0f;
    [unroll]
    for (uint i = 0; i < 4; ++i)
        result += mul(float4(vertex, 1.0f), SkinMatrix[joints[i]]).xyz * weights[i];
    return result;
}

float3 SkinDirection(float3 direction, uint4 joints, float4 weights, bool normal)
{
    float3 result = 0.0f;
    [unroll]
    for (uint i = 0; i < 4; ++i)
    {
        const float4 source = float4(direction, 0.0f);
        const float3 transformed = normal ? mul(source, SkinNormalMatrix[joints[i]]).xyz :
                                           mul(source, SkinMatrix[joints[i]]).xyz;
        result += transformed * weights[i];
    }
    return result;
}
#endif
