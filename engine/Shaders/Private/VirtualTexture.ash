// Keep page extent and table header layout in sync with VirtualSceneRendering.cpp.
static const uint VirtualTileSize = 64u;
static const uint VirtualTileBorder = 4u;
static const uint VirtualTileExtent = 72u;

void RecordVirtualPage(RWByteAddressBuffer feedback, uint page, uint flags, bool coalesce)
{
    uint previous;
#if defined(__SHADER_TARGET_MAJOR) && __SHADER_TARGET_MAJOR >= 6
    // Feedback is a bitwise union. Lanes requesting the same page need just one atomic,
    // including when only part of a wave participates in a masked shadow or anisotropic tap.
    if (coalesce && WaveActiveAllEqual(page))
    {
        const uint combined = WaveActiveBitOr(flags);
        if (WaveIsFirstLane())
            feedback.InterlockedOr(4u * page, combined, previous);
        return;
    }
#endif
    feedback.InterlockedOr(4u * page, flags, previous);
}

float4 SampleMappedTap(Texture2D<float4> atlas, Texture2D<float4> tail, SamplerState state,
    uint mapping, float2 uv, uint desired, uint2 tile, uint2 size, float2 atlasSize)
{
    if (mapping == 0u) return tail.SampleLevel(state, uv, 0);
    const uint selected = (mapping >> 16u) & 255u;
    const uint2 selectedTile = tile >> (selected - desired);
    const float2 texel = uv * float2(max(size >> selected, 1u));
    const float2 firstTexel = float2(mapping & 255u, (mapping >> 8u) & 255u) * VirtualTileExtent;
    const float2 atlasUV = (firstTexel + VirtualTileBorder + texel - float2(selectedTile * VirtualTileSize)) / atlasSize;
    return atlas.SampleLevel(state, atlasUV, 0);
}

float4 SampleVirtualMip(Texture2D<float4> atlas, ByteAddressBuffer table,
    RWByteAddressBuffer feedback, Texture2D<float4> tail, SamplerState samplerState,
    float2 uv, uint desired, uint firstTail, bool record, uint shadowFeedback, uint columns, bool coalesce)
{
    const uint pageWords = 2u + firstTail * 4u;
    [loop] for (uint mip = desired; mip < firstTail; ++mip)
    {
        const uint4 desc = table.Load4(4u * (2u + mip * 4u)); // width, height, first page, columns
        const float2 texel = uv * float2(desc.xy);
        const uint2 tile = uint2(texel) / VirtualTileSize;
        const uint page = desc.z + tile.y * desc.w + tile.x;
        const uint location = table.Load(4u * (pageWords + page));
        if (record && (mip == desired || location != 0 || mip + 1u == firstTail))
            RecordVirtualPage(feedback, page, shadowFeedback | (location == 0 ? 3u : 1u | (shadowFeedback << 1u)), coalesce);
        if (location != 0)
        {
            const uint slot = location - 1u;
            const float2 firstTexel = float2(slot % columns, slot / columns) * VirtualTileExtent;
            uint atlasWidth, atlasHeight;
            atlas.GetDimensions(atlasWidth, atlasHeight);
            const float2 atlasUV = (firstTexel + VirtualTileBorder + texel -
                float2(tile * VirtualTileSize)) / float2(atlasWidth, atlasHeight);
            return atlas.SampleLevel(samplerState, atlasUV, 0);
        }
    }
    return tail.SampleLevel(samplerState, uv, max(float(int(desired) - int(firstTail)), 0.0f));
}

float4 SampleVirtualTexture(Texture2D<float4> atlas, ByteAddressBuffer table,
    RWByteAddressBuffer feedback, Texture2D<float4> tail, SamplerState samplerState,
    float2 uv, float4 screenPosition, uint shadowFeedback, bool writeFeedback = true)
{
    const uint4 header = table.Load4(0);
    const uint firstTail = header.x;
    const bool coalesce = (header.y & 0x40000000u) != 0u;
    const float2 sourceSize = float2(header.zw);
    const float2 ddxUV = ddx(uv);
    const float2 ddyUV = ddy(uv);
    const float2 gx = ddxUV * sourceSize;
    const float2 gy = ddyUV * sourceSize;
    const float xx = dot(gx, gx), yy = dot(gy, gy);
    float2 axis;
    float major, minor;
    [branch] if ((header.y & 0x20000000u) != 0u)
    {
        // Eigenvectors of J^T J supply the two screen-space directions.
        // Convert the major vector back to UV before crossing virtual tiles.
        // det(J) / sigma_max avoids subtracting nearly equal eigenvalues when
        // both pixel derivatives are large but almost parallel at a grazing angle.
        const float xy = dot(gx, gy);
        const float delta = length(float2(xx - yy, 2 * xy));
        const float lambda = 0.5f * (xx + yy + delta);
        const float2 e = (xx >= yy) ? float2(lambda - yy, xy) : float2(xy, lambda - xx);
        const float2 dir = e * rsqrt(max(dot(e, e), 1e-20f));
        major = sqrt(lambda);
        minor = abs(gx.x * gy.y - gx.y * gy.x) * rsqrt(max(lambda, 1e-12f));
        axis = ddxUV * dir.x + ddyUV * dir.y;
    }
    else
    {
        major = sqrt(max(xx, yy));
        minor = sqrt(min(xx, yy));
        axis = xx >= yy ? ddxUV : ddyUV;
    }
    minor = max(max(minor, major * 0.25f), 1.0f);
    const float lod = max(log2(minor), 0.0f);
    const uint coarse = uint(lod);
    const uint2 pixel = uint2(screenPosition.xy);
    // Rotate feedback subsampling across tiled screen positions. Border and atlas lookups
    // are independent of these requests, so missing feedback never creates an invalid sample.
    const bool record = writeFeedback && (((pixel.x ^ (pixel.y * 3u)) & 3u) == 0u || major > minor * 2.0f);
    const uint taps = clamp(uint(ceil(major / minor)), 1u, 4u);
    float4 value = 0;
    if ((header.y & 0x80000000u) != 0u)
    {
        uint width, height;
        atlas.GetDimensions(width, height);
        const float blend = frac(lod);
        const uint4 layoutA = table.Load4(8u + min(coarse, firstTail - 1u) * 16u);
        const uint2 layoutB = table.Load2(16u + min(coarse + 1u, firstTail - 1u) * 16u);
        const uint fineTag = 0x8000u + coarse;
        const uint resident = shadowFeedback | 1u | (shadowFeedback << 1u);
        const uint missing = shadowFeedback | 3u;
        uint lastPage = 0xffffffffu, lastParent = 0xffffffffu;
        [loop] for (uint tap = 0; tap < taps; ++tap)
        {
            const float2 at = min(frac(uv + axis * ((float(tap) + 0.5f) / float(taps) - 0.5f)), asfloat(0x3f7fffffu));
            if (coarse >= firstTail)
            {
                const float4 a = tail.SampleLevel(samplerState, at, coarse - firstTail);
                const float4 b = tail.SampleLevel(samplerState, at, coarse + 1u - firstTail);
                value += lerp(a,b,blend);
                continue;
            }
            const uint2 tile = uint2(at * float2(layoutA.xy)) / VirtualTileSize;
            const uint page = layoutA.z + tile.y * layoutA.w + tile.x;
            const uint2 pair = table.Load2(4u * (2u + firstTail * 4u + page * 2u));
            const bool fine = (pair.x >> 16u) == fineTag;
            // Every paged tap requests both ideal levels, even at integer
            // LOD. A missing coarse level additionally touches its ancestor.
            if (record && page != lastPage)
            {
                lastPage = page;
                RecordVirtualPage(feedback, page, fine ? resident : missing, coalesce);
                if (coarse + 1u < firstTail)
                {
                    const uint parent = layoutB.x + (tile.y >> 1u) * layoutB.y + (tile.x >> 1u);
                    if (parent != lastParent)
                    {
                        lastParent = parent;
                        const uint level = pair.y ? ((pair.y >> 16u) & 255u) : firstTail - 1u;
                        RecordVirtualPage(feedback, parent, (pair.y >> 16u) == fineTag + 1u ? resident : missing, coalesce);
                        if (level > coarse + 1u)
                        {
                            const uint2 root = tile >> (level - coarse);
                            const uint2 desc = table.Load2(16u + level * 16u);
                            RecordVirtualPage(feedback, desc.x + root.y * desc.y + root.x, pair.y ? resident : missing, coalesce);
                        }
                    }
                }
            }
            const float4 a = SampleMappedTap(atlas, tail, samplerState, pair.x, at, coarse, tile, header.zw, float2(width,height));
            float4 result = a;
            // On a miss both levels address the same physical sample.
            [branch] if (fine && blend > 0)
            {
                const float4 b = SampleMappedTap(atlas, tail, samplerState, pair.y, at, coarse, tile, header.zw, float2(width,height));
                result = lerp(a, b, blend);
            }
            value += result;
        }
        return value / float(taps);
    }
    [loop] for (uint tap = 0; tap < taps; ++tap)
    {
        const float2 sampleUV = min(frac(uv + axis * ((float(tap) + 0.5f) / float(taps) - 0.5f)), asfloat(0x3f7fffffu));
        const uint columns = header.y & 0x1fffffffu;
        const float4 a = SampleVirtualMip(atlas, table, feedback, tail, samplerState, sampleUV, coarse, firstTail, record, shadowFeedback, columns, coalesce);
        const float4 b = SampleVirtualMip(atlas, table, feedback, tail, samplerState, sampleUV, coarse + 1u, firstTail, record, shadowFeedback, columns, coalesce);
        value += lerp(a, b, frac(lod));
    }
    return value / float(taps);
}
