#ifndef ANT_DOUBLE_FLOAT_OPERATIONS_USH
#define ANT_DOUBLE_FLOAT_OPERATIONS_USH

#include "DoubleFloat.ash"

FDFScalar DFPromote(float value)
{
    return MakeDFScalar(value, 0.0f);
}

float DFDemote(FDFScalar value)
{
    return value.High + value.Low;
}

FDFScalar DFAdd(FDFScalar left, FDFScalar right)
{
    float sum = left.High + right.High;
    float bVirtual = sum - left.High;
    float aVirtual = sum - bVirtual;
    float low = (left.High - aVirtual) + (right.High - bVirtual) + left.Low + right.Low;
    return MakeDFScalar(sum, low);
}

FDFScalar DFSubtract(FDFScalar left, FDFScalar right)
{
    return DFAdd(left, MakeDFScalar(-right.High, -right.Low));
}

FDFScalar DFMultiply(FDFScalar left, FDFScalar right)
{
    float product = left.High * right.High;
    float low = (left.High * right.Low) + (left.Low * right.High);
    return MakeDFScalar(product, low);
}

FDFVector3 DFAdd(FDFVector3 left, FDFVector3 right)
{
    FDFVector3 result;
    result.High = left.High + right.High;
    result.Low = left.Low + right.Low;
    return result;
}

float3 DFDemote(FDFVector3 value)
{
    return value.High + value.Low;
}

FDFVector3 DFTransformPosition(FDFMatrix matrix, FDFVector3 position)
{
    float4 high = mul(float4(position.High, 1.0f), matrix.High);
    float4 low = mul(float4(position.Low, 0.0f), matrix.High) + mul(float4(position.High, 1.0f), matrix.Low);
    return MakeDFVector3(high.xyz, low.xyz);
}

FDFVector3 DFTransformVector(FDFMatrix matrix, FDFVector3 vector)
{
    float4 high = mul(float4(vector.High, 0.0f), matrix.High);
    float4 low = mul(float4(vector.Low, 0.0f), matrix.High) + mul(float4(vector.High, 0.0f), matrix.Low);
    return MakeDFVector3(high.xyz, low.xyz);
}

#endif
