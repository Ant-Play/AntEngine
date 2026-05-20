#ifndef ANT_LARGE_WORLD_COORDINATES_USH
#define ANT_LARGE_WORLD_COORDINATES_USH

#include "DoubleFloat.ash"
#include "DoubleFloatOperations.ash"

struct FLWCScalar
{
    float Tile;
    float Offset;
};

struct FLWCVector3
{
    float3 Tile;
    float3 Offset;
};

static const float ANT_LWC_TILE_SIZE = 2097152.0f;

FDFScalar LWCPromote(FLWCScalar value)
{
    return MakeDFScalar(value.Tile * ANT_LWC_TILE_SIZE, value.Offset);
}

FDFVector3 LWCPromote(FLWCVector3 value)
{
    return MakeDFVector3(value.Tile * ANT_LWC_TILE_SIZE, value.Offset);
}

float3 LWCDemote(FLWCVector3 value)
{
    return DFDemote(LWCPromote(value));
}

#endif
