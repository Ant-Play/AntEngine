#ifndef ANT_WORLD_SPACE_MATH_USH
#define ANT_WORLD_SPACE_MATH_USH

#include "LWCOperations.ash"

FLWCVector3 MakeWorldSpacePosition(float3 tile, float3 offset)
{
    FLWCVector3 value;
    value.Tile = tile;
    value.Offset = offset;
    return value;
}

float3 WorldSpaceToRenderRelative(FLWCVector3 worldPosition, FDFVector3 renderOrigin)
{
    return LWCToRenderRelative(worldPosition, renderOrigin);
}

#endif
