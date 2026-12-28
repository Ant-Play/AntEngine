float2 DiffuseGIDirectionUV(float3 direction)
{
    const float3 octahedron = direction / max(dot(abs(direction), float3(1, 1, 1)), 1e-8f);
    const float2 folded = octahedron.z >= 0 ? octahedron.xy :
        (1.0f - abs(octahedron.yx)) * (step(0.0f, octahedron.xy) * 2.0f - 1.0f);
    return saturate(folded * .5f + .5f);
}

uint DiffuseGIDirectionBin(float3 direction)
{
    const uint2 cell = min(uint2(DiffuseGIDirectionUV(direction) * 4.0f), 3u);
    return cell.x + cell.y * 4u;
}

uint DiffuseGIProbeIndex(uint3 location, uint3 size)
{
    return (location.z * size.y + location.y) * size.x + location.x;
}

uint3 DiffuseGIProbeCell(uint index, uint3 size)
{
    const uint slice = size.x * size.y;
    return uint3(index % size.x, (index % slice) / size.x, index / slice);
}

uint DiffuseGIPhysicalProbe(uint3 location, uint3 size, uint3 offset)
{
    return DiffuseGIProbeIndex((location + offset) % size, size);
}

uint DiffuseGISkyAddress(uint lobe)
{
    return (6u + lobe / 2u) * 16u + 8u + (lobe & 1u) * 4u;
}

uint DiffuseGIHistoryAddress(uint lobe)
{
    // Old radiance and sky fill the reserved .zw words of two moment records.
    return (9u + lobe * 2u) * 16u + 8u;
}

uint DiffuseGIVisibilityHistory(uint recordBytes)
{
    // 16 float2 moments and one padded validity word precede the two sets of secondary lobes.
    return recordBytes - 2u * 6u * 12u - 144u;
}

uint DiffuseGISecondaryAddress(uint recordBytes, uint lobe)
{
    return recordBytes - 6u * 12u + lobe * 12u;
}
