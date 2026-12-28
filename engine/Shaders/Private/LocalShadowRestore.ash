// Tile and source have identical pixel coordinates and D32 depth.
// Use a depth-only draw because a D3D12 depth subresource cannot be
// copied as an arbitrary subrectangle with CopyTextureRegion.
Texture2D<float> StationaryDepth : register(t0);

float PSMain(float4 position : SV_Position) : SV_Depth
{
    return StationaryDepth.Load(int3(int2(position.xy), 0));
}
