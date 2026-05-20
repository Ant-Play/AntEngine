#ifndef ANT_DOUBLE_FLOAT_USH
#define ANT_DOUBLE_FLOAT_USH

struct FDFScalar
{
    float High;
    float Low;
};

struct FDFVector2
{
    float2 High;
    float2 Low;
};

struct FDFVector3
{
    float3 High;
    float3 Low;
};

struct FDFVector4
{
    float4 High;
    float4 Low;
};

struct FDFMatrix
{
    float4x4 High;
    float4x4 Low;
};

struct FDFInverseMatrix
{
    float4x4 High;
    float4x4 Low;
};

FDFScalar MakeDFScalar(float high, float low)
{
    FDFScalar value;
    value.High = high;
    value.Low = low;
    return value;
}

FDFVector3 MakeDFVector3(float3 high, float3 low)
{
    FDFVector3 value;
    value.High = high;
    value.Low = low;
    return value;
}

#endif
