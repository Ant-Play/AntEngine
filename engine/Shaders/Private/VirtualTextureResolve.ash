// A nested tile and its immediate parent always cover the same UV tap.
// Resolve the trilinear pair when mappings change. Read only the independent
// raw plane so no lane depends on the resolve order of other pages.
RWByteAddressBuffer PageTable : register(u0);

[numthreads(64, 1, 1)]
void CSMain(uint3 thread : SV_DispatchThreadID)
{
    const uint page = thread.x;
    const uint2 header = PageTable.Load2(0);
    const uint firstTail = header.x;
    const uint columns = header.y & 0x1fffffffu;
    const uint resolvedStart = 2u + firstTail * 4u;
    uint bytes;
    PageTable.GetDimensions(bytes);
    const uint pages = (bytes / 4u - resolvedStart) / 3u;
    if (page >= pages)
        return;

    uint mip = 0;
    uint4 desc = PageTable.Load4(8);
    [loop] while (mip + 1u < firstTail)
    {
        const uint4 next = PageTable.Load4(8u + (mip + 1u) * 16u);
        if (page < next.z)
            break;
        ++mip;
        desc = next;
    }
    const uint relative = page - desc.z;
    uint2 tile = uint2(relative % desc.w, relative / desc.w);
    const uint rawStart = resolvedStart + 2u * pages;
    const uint desired = mip;
    uint2 result = 0;
    [loop] for (; mip < firstTail; ++mip)
    {
        const uint address = desc.z + tile.y * desc.w + tile.x;
        const uint location = PageTable.Load((rawStart + address) * 4u);
        if (location != 0u)
        {
            const uint slot = location - 1u;
            const uint packed = 0x80000000u | (mip << 16u) | ((slot / columns) << 8u) | (slot % columns);
            if (mip == desired) result.x = packed;
            else
            {
                result.y = packed;
                if (result.x == 0u) result.x = packed;
                break;
            }
        }
        tile >>= 1u;
        if (mip + 1u < firstTail)
            desc = PageTable.Load4(8u + (mip + 1u) * 16u);
    }
    PageTable.Store2((resolvedStart + page * 2u) * 4u, result);
}
