#ifndef ANT_LWC_OPERATIONS_USH
#define ANT_LWC_OPERATIONS_USH

#include "LargeWorldCoordinates.ash"

float3 LWCToRenderRelative(FLWCVector3 worldPosition, FDFVector3 renderOrigin)
{
    return DFDemote(DFAdd(LWCPromote(worldPosition), MakeDFVector3(-renderOrigin.High, -renderOrigin.Low)));
}

FLWCVector3 LWCAddOffset(FLWCVector3 value, float3 offset)
{
    value.Offset += offset;
    return value;
}

#endif
