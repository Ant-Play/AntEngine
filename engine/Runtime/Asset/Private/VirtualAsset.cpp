#include "VirtualAsset.h"

#include "AntMeshLoader.h"
#include "AssetImporter.h"
#include "TextureAsset.h"
#include "VirtualGeometryCook.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace Ant::Asset
{
    namespace
    {
        constexpr std::string_view Magic = "ANTVIRTUAL1\n";
        constexpr std::string_view GroupedGeometryMagic = "ANTVIRTUAL2\n";
        constexpr std::string_view GeometryHierarchyMagic = "ANTVIRTUAL3\n";
        constexpr std::uint32_t MaximumPages = 1u << 20;
        constexpr std::uint32_t MaximumTextureDimension = 16384;
        constexpr std::uint64_t BinaryFallbackThreshold = 16 * 1024 * 1024;

        std::uint32_t Tiles(std::uint32_t texels) noexcept
        {
            return (texels + VirtualTileSize - 1) / VirtualTileSize;
        }

        std::uint32_t Wrap(int coordinate, std::uint32_t size) noexcept
        {
            const int extent = static_cast<int>(size);
            return static_cast<std::uint32_t>((coordinate % extent + extent) % extent);
        }

        TextureMip MakePackedMip(const TextureMip& mip)
        {
            TextureMip packed{mip.m_Width, mip.m_Height, mip.m_Width * 4, {}};
            packed.m_Pixels.resize(static_cast<std::size_t>(packed.m_RowPitchInBytes) * packed.m_Height);
            for (std::size_t row = 0; row < mip.m_Height; ++row)
                std::memcpy(packed.m_Pixels.data() + row * packed.m_RowPitchInBytes,
                    mip.m_Pixels.data() + row * mip.m_RowPitchInBytes, packed.m_RowPitchInBytes);
            return packed;
        }

        double DecodeColor(double normalized) noexcept
        {
            return normalized <= 0.04045 ? normalized / 12.92
                : std::pow((normalized + 0.055) / 1.055, 2.4);
        }

        double EncodeColor(double linear) noexcept
        {
            return linear <= 0.0031308 ? linear * 12.92
                : 1.055 * std::pow(linear, 1 / 2.4) - 0.055;
        }

        TextureMip Downsample(const TextureMip& source, bool srgb, std::stop_token stop)
        {
            const auto width = std::max(1u, source.m_Width / 2);
            const auto height = std::max(1u, source.m_Height / 2);
            TextureMip mip{width, height, width * 4, std::vector<std::uint8_t>(width * height * 4)};
            for (std::uint32_t y = 0; y < height; ++y)
            {
                if (stop.stop_requested())
                    throw std::runtime_error("virtual texture build was canceled");
                for (std::uint32_t x = 0; x < width; ++x)
                {
                    // Cover all source texels, including the last row/column of odd-sized mips.
                    const auto x0 = x * source.m_Width / width;
                    const auto x1 = (x + 1) * source.m_Width / width;
                    const auto y0 = y * source.m_Height / height;
                    const auto y1 = (y + 1) * source.m_Height / height;
                    const auto count = static_cast<double>((x1 - x0) * (y1 - y0));
                    for (std::size_t component = 0; component < 4; ++component)
                    {
                        const bool convertColor = srgb && component < 3;
                        double value = 0;
                        for (auto sy = y0; sy < y1; ++sy)
                            for (auto sx = x0; sx < x1; ++sx)
                            {
                                const auto sample = source.m_Pixels[sy * source.m_RowPitchInBytes + sx * 4 + component] / 255.0;
                                value += convertColor ? DecodeColor(sample) : sample;
                            }
                        value /= count;
                        mip.m_Pixels[(y * width + x) * 4 + component] = static_cast<std::uint8_t>(
                            std::lround(255 * std::clamp(convertColor ? EncodeColor(value) : value, 0.0, 1.0)));
                    }
                }
            }
            return mip;
        }

        std::string BuildTexture(
            const TextureAsset& texture, VirtualAssetIndex& index, std::string& payload, std::stop_token stop)
        {
            if (texture.GetBytesPerPixel() != 4)
                throw std::runtime_error("virtual texture pages require RGBA8 UNORM or sRGB source data");
            if (texture.GetWidth() > MaximumTextureDimension || texture.GetHeight() > MaximumTextureDimension)
                throw std::runtime_error("virtual texture source exceeds 16384 texels per axis");

            std::vector<TextureMip> mips;
            for (const auto& mip : texture.GetMips())
                mips.push_back(MakePackedMip(mip));
            while (mips.back().m_Width > 1 || mips.back().m_Height > 1)
                mips.push_back(Downsample(mips.back(), texture.GetFormat() == TexturePixelFormat::R8G8B8A8Srgb, stop));

            std::string page(VirtualTileBytes, '\0');
            std::size_t firstTail = 0;
            for (const auto& mip : mips)
            {
                if (mip.m_Width <= VirtualTileSize && mip.m_Height <= VirtualTileSize)
                    break;
                ++firstTail;
                index.m_TextureMips.push_back({
                    mip.m_Width, mip.m_Height, static_cast<std::uint32_t>(index.m_Pages.size())});
                for (std::uint32_t tileY = 0; tileY < Tiles(mip.m_Height); ++tileY)
                for (std::uint32_t tileX = 0; tileX < Tiles(mip.m_Width); ++tileX)
                {
                    if (stop.stop_requested())
                        throw std::runtime_error("virtual texture build was canceled");
                    for (std::uint32_t pageY = 0; pageY < VirtualTileExtent; ++pageY)
                    for (std::uint32_t pageX = 0; pageX < VirtualTileExtent; ++pageX)
                    {
                        const auto x = Wrap(static_cast<int>(tileX * VirtualTileSize + pageX) -
                            static_cast<int>(VirtualTileBorder), mip.m_Width);
                        const auto y = Wrap(static_cast<int>(tileY * VirtualTileSize + pageY) -
                            static_cast<int>(VirtualTileBorder), mip.m_Height);
                        std::memcpy(page.data() + (pageY * VirtualTileExtent + pageX) * 4,
                            mip.m_Pixels.data() + y * mip.m_RowPitchInBytes + x * 4, 4);
                    }
                    (void)WriteVirtualPage(index, payload, page);
                }
            }
            if (firstTail == 0)
                throw std::runtime_error("virtual texture requires at least one mip larger than a tile");
            std::vector<TextureMip> tail(
                std::make_move_iterator(mips.begin() + firstTail), std::make_move_iterator(mips.end()));
            return SaveAntTexture(TextureAsset(texture.GetFormat(), std::move(tail)));
        }

        struct IndexReader
        {
            std::string_view m_Bytes;

            std::string_view Take(std::size_t count)
            {
                if (count > m_Bytes.size())
                    throw std::runtime_error("truncated virtual asset index");
                const auto prefix = m_Bytes.substr(0, count);
                m_Bytes.remove_prefix(count);
                return prefix;
            }

            std::uint32_t ReadUInt()
            {
                const auto raw = Take(4);
                std::uint32_t value = 0;
                for (unsigned byte = 0; byte < 4; ++byte)
                    value |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(raw[byte])) << (8 * byte);
                return value;
            }
        };

        std::string SaveIndex(const VirtualAssetIndex& index)
        {
            std::string bytes(index.m_GeometryGroups.empty() ? Magic : GeometryHierarchyMagic);
            WriteVirtualUInt(bytes, static_cast<std::uint32_t>(index.m_Pages.size()));
            for (const auto& page : index.m_Pages)
            {
                WriteVirtualUInt(bytes, page.m_Size);
                bytes.append(reinterpret_cast<const char*>(page.m_Digest.data()), page.m_Digest.size());
            }
            if (index.m_Type == AssetType::Texture)
            {
                WriteVirtualUInt(bytes, static_cast<std::uint32_t>(index.m_TextureMips.size()));
                for (const auto& mip : index.m_TextureMips)
                {
                    WriteVirtualUInt(bytes, mip.m_Width);
                    WriteVirtualUInt(bytes, mip.m_Height);
                    WriteVirtualUInt(bytes, mip.m_FirstPage);
                }
            }
            else
            {
                WriteVirtualUInt(bytes, static_cast<std::uint32_t>(index.m_GeometryClusters.size()));
                for (const auto& cluster : index.m_GeometryClusters)
                {
                    for (const auto value : cluster.m_Min)
                        WriteVirtualUInt(bytes, std::bit_cast<std::uint32_t>(value));
                    for (const auto value : cluster.m_Max)
                        WriteVirtualUInt(bytes, std::bit_cast<std::uint32_t>(value));
                    WriteVirtualUInt(bytes, cluster.m_Section);
                    WriteVirtualUInt(bytes, static_cast<std::uint32_t>(cluster.m_Lods.size()));
                    for (const auto& lod : cluster.m_Lods)
                    {
                        WriteVirtualUInt(bytes, lod.m_Page);
                        WriteVirtualUInt(bytes, lod.m_VertexCount);
                        WriteVirtualUInt(bytes, lod.m_IndexCount);
                        WriteVirtualUInt(bytes, std::bit_cast<std::uint32_t>(lod.m_Error));
                    }
                }
                if (!index.m_GeometryGroups.empty())
                {
                    WriteVirtualUInt(bytes, static_cast<std::uint32_t>(index.m_GeometryGroups.size()));
                    for (const auto& group : index.m_GeometryGroups)
                    {
                        WriteVirtualUInt(bytes, group.m_FirstCluster);
                        WriteVirtualUInt(bytes, group.m_ClusterCount);
                        WriteVirtualUInt(bytes, group.m_FirstIndex);
                        WriteVirtualUInt(bytes, group.m_IndexCount);
                        WriteVirtualUInt(bytes, std::bit_cast<std::uint32_t>(group.m_Error));
                    }
                    for (const auto vertex : index.m_GeometryGroupIndices)
                        WriteVirtualUInt(bytes, vertex);
                }
            }
            return bytes;
        }

        void LoadTextureIndex(IndexReader& reader, VirtualAssetIndex& index)
        {
            const auto count = reader.ReadUInt();
            if (count == 0 || count > 16)
                throw std::runtime_error("invalid virtual texture mip count");
            std::uint64_t pages = 0;
            for (std::uint32_t m = 0; m < count; ++m)
            {
                const VirtualTextureMip mip{reader.ReadUInt(), reader.ReadUInt(), reader.ReadUInt()};
                if (mip.m_Width == 0 || mip.m_Height == 0 || mip.m_Width > MaximumTextureDimension ||
                    mip.m_Height > MaximumTextureDimension || mip.m_FirstPage != pages ||
                    (mip.m_Width <= VirtualTileSize && mip.m_Height <= VirtualTileSize))
                    throw std::runtime_error("invalid virtual texture mip layout");
                if (!index.m_TextureMips.empty())
                {
                    const auto& prev = index.m_TextureMips.back();
                    if (mip.m_Width != std::max(1u, prev.m_Width / 2) ||
                        mip.m_Height != std::max(1u, prev.m_Height / 2))
                        throw std::runtime_error("invalid virtual texture mip dimensions");
                }
                pages += static_cast<std::uint64_t>(Tiles(mip.m_Width)) * Tiles(mip.m_Height);
                index.m_TextureMips.push_back(mip);
            }
            const auto& last = index.m_TextureMips.back();
            if (pages != index.m_Pages.size() || last.m_Width / 2 > VirtualTileSize ||
                last.m_Height / 2 > VirtualTileSize)
                throw std::runtime_error("invalid mip tail or virtual texture page count");
        }

        void LoadGeometryIndex(IndexReader& reader, VirtualAssetIndex& index)
        {
            const auto count = reader.ReadUInt();
            if (count == 0 || count > index.m_Pages.size())
                throw std::runtime_error("invalid virtual geometry cluster count");
            std::uint32_t page = 0;
            for (std::uint32_t n = 0; n < count; ++n)
            {
                VirtualGeometryCluster cluster;
                for (auto& value : cluster.m_Min) value = std::bit_cast<float>(reader.ReadUInt());
                for (auto& value : cluster.m_Max) value = std::bit_cast<float>(reader.ReadUInt());
                for (std::size_t axis = 0; axis < 3; ++axis)
                    if (!std::isfinite(cluster.m_Min[axis]) || !std::isfinite(cluster.m_Max[axis]) ||
                        cluster.m_Min[axis] > cluster.m_Max[axis])
                        throw std::runtime_error("invalid virtual cluster bounds");
                cluster.m_Section = reader.ReadUInt();
                if (!index.m_GeometryClusters.empty() &&
                    cluster.m_Section < index.m_GeometryClusters.back().m_Section)
                    throw std::runtime_error("virtual geometry clusters are out of section order");
                const auto lodCount = reader.ReadUInt();
                if (lodCount == 0 || lodCount > 4)
                    throw std::runtime_error("invalid virtual cluster LOD count");
                float error = std::numeric_limits<float>::max();
                std::uint32_t indexCount = 0;
                for (std::uint32_t l = 0; l < lodCount; ++l)
                {
                    const VirtualGeometryLod lod{reader.ReadUInt(), reader.ReadUInt(), reader.ReadUInt(),
                        std::bit_cast<float>(reader.ReadUInt())};
                    if (lod.m_Page != page || page >= index.m_Pages.size() || lod.m_VertexCount == 0 ||
                        lod.m_VertexCount > VirtualClusterVertices || lod.m_IndexCount == 0 ||
                        lod.m_IndexCount % 3 != 0 || lod.m_IndexCount > VirtualClusterTriangles * 3 ||
                        lod.m_IndexCount <= indexCount || !std::isfinite(lod.m_Error) ||
                        lod.m_Error < 0 || lod.m_Error > error || index.m_Pages[page].m_Size !=
                            (lod.m_VertexCount * VirtualVertexFloatCount + lod.m_IndexCount) * 4)
                        throw std::runtime_error("invalid virtual cluster LOD layout");
                    error = lod.m_Error;
                    indexCount = lod.m_IndexCount;
                    index.m_Pages[page].m_VertexCount = lod.m_VertexCount;
                    ++page;
                    cluster.m_Lods.push_back(lod);
                }
                if (cluster.m_Lods.back().m_Error != 0)
                    throw std::runtime_error("missing full-detail virtual cluster LOD");
                index.m_DetailTriangles += cluster.m_Lods.back().m_IndexCount / 3;
                index.m_MaxResidentError = std::max(index.m_MaxResidentError, cluster.m_Lods.front().m_Error);
                index.m_GeometryClusters.push_back(std::move(cluster));
            }
            if (page != index.m_Pages.size())
                throw std::runtime_error("unreferenced virtual geometry pages");
        }

        void LoadGeometryGroups(IndexReader& reader, VirtualAssetIndex& index, bool nested)
        {
            const auto& clusters = index.m_GeometryClusters;
            const auto count = reader.ReadUInt();
            if (count == 0 || count > clusters.size() / (nested ? 2 : 4) || count > reader.m_Bytes.size() / 20)
                throw std::runtime_error("invalid virtual geometry group count");
            std::vector<std::uint64_t> vertexEnds{0};
            std::vector<std::uint64_t> indexEnds{0};
            vertexEnds.reserve(clusters.size() + 1);
            indexEnds.reserve(clusters.size() + 1);
            for (const auto& cluster : clusters)
            {
                vertexEnds.push_back(vertexEnds.back() + cluster.m_Lods.front().m_VertexCount);
                indexEnds.push_back(indexEnds.back() + cluster.m_Lods.front().m_IndexCount);
            }
            std::vector<std::uint32_t> roots;
            std::vector<std::uint64_t> savedIndices;
            savedIndices.reserve(count);
            std::uint32_t precedingEndCluster = 0;
            std::uint64_t endIndex = 0;
            index.m_GeometryGroups.reserve(count);
            for (std::uint32_t n = 0; n < count; ++n)
            {
                VirtualGeometryGroup group{reader.ReadUInt(), reader.ReadUInt(), reader.ReadUInt(),
                    reader.ReadUInt(), std::bit_cast<float>(reader.ReadUInt())};
                if (group.m_FirstCluster >= clusters.size() || group.m_ClusterCount < 4 ||
                    (!nested && group.m_ClusterCount > VirtualGeometryGroupClusters) ||
                    group.m_ClusterCount > clusters.size() - group.m_FirstCluster || group.m_FirstIndex != endIndex ||
                    group.m_IndexCount == 0 || group.m_IndexCount % 3 != 0 || !std::isfinite(group.m_Error))
                    throw std::runtime_error("invalid virtual geometry group layout");
                const auto endCluster = group.m_FirstCluster + group.m_ClusterCount;
                if (endCluster < precedingEndCluster || (!nested && group.m_FirstCluster < precedingEndCluster))
                    throw std::runtime_error("virtual geometry groups are out of postorder");
                const auto section = clusters[group.m_FirstCluster].m_Section;
                const auto leafIndices = indexEnds[endCluster] - indexEnds[group.m_FirstCluster];
                auto sourceIndices = leafIndices;
                while (!roots.empty())
                {
                    const auto childId = roots.back();
                    const auto& child = index.m_GeometryGroups[childId];
                    const auto childEnd = child.m_FirstCluster + child.m_ClusterCount;
                    if (childEnd <= group.m_FirstCluster)
                        break;
                    if (child.m_FirstCluster < group.m_FirstCluster || childEnd > endCluster ||
                        child.m_ClusterCount == group.m_ClusterCount || group.m_Error < child.m_Error)
                        throw std::runtime_error("virtual geometry groups overlap without strict containment");
                    group.m_Level = std::max(group.m_Level, child.m_Level + 1);
                    sourceIndices -= savedIndices[childId];
                    roots.pop_back();
                }
                for (auto child = group.m_FirstCluster; child < endCluster; ++child)
                {
                    const auto& cluster = clusters[child];
                    if (cluster.m_Section != section || group.m_Error < cluster.m_Lods.front().m_Error)
                        throw std::runtime_error("virtual geometry group disagrees with its children");
                }
                if (group.m_Level > VirtualGeometryGroupLevels || group.m_IndexCount >= sourceIndices)
                    throw std::runtime_error("virtual geometry group does not reduce its children");
                roots.push_back(n);
                savedIndices.push_back(leafIndices - group.m_IndexCount);
                endIndex += group.m_IndexCount;
                precedingEndCluster = endCluster;
                index.m_GeometryGroups.push_back(group);
            }
            if (endIndex * 4 != reader.m_Bytes.size())
                throw std::runtime_error("invalid virtual geometry group indices size");

            index.m_GeometryGroupIndices.reserve(static_cast<std::size_t>(endIndex));
            for (const auto& group : index.m_GeometryGroups)
            {
                const auto firstVertex = vertexEnds[group.m_FirstCluster];
                const auto endVertex = vertexEnds[group.m_FirstCluster + group.m_ClusterCount];
                for (std::uint32_t i = 0; i < group.m_IndexCount; ++i)
                {
                    const auto vertex = reader.ReadUInt();
                    if (vertex < firstVertex || vertex >= endVertex)
                        throw std::runtime_error("virtual geometry group index crosses its child vertex range");
                    index.m_GeometryGroupIndices.push_back(vertex);
                }
            }
        }
    }

    void WriteVirtualUInt(std::string& output, std::uint32_t value)
    {
        for (unsigned shift = 0; shift < 32; shift += 8)
            output.push_back(static_cast<char>((value >> shift) & 0xff));
    }

    std::uint32_t WriteVirtualPage(VirtualAssetIndex& index, std::string& payload, std::string_view page)
    {
        if (index.m_Pages.size() >= MaximumPages)
            throw std::runtime_error("virtual asset page count exceeds the package limit");
        const auto number = static_cast<std::uint32_t>(index.m_Pages.size());
        index.m_Pages.push_back({
            .m_Offset = payload.size(),
            .m_Size = static_cast<std::uint32_t>(page.size()),
            .m_Digest = Ant::ComputeSha256(std::as_bytes(std::span(page)))});
        payload.append(page);
        return number;
    }

    Ant::Result<VirtualAssetBuild, std::string> BuildVirtualAsset(
        AssetType type, std::string_view source, std::stop_token stop)
    {
        using Result = Ant::Result<VirtualAssetBuild, std::string>;
        try
        {
            VirtualAssetBuild build;
            VirtualAssetIndex index{.m_Type = type};
            if (type == AssetType::Texture)
            {
                AssetData data{.m_Type = type, .m_SourceFile = "Virtual.anttex"};
                const auto decoded = AssetImporter::CreateDefault().Import(data, std::as_bytes(std::span(source)));
                if (!decoded.IsValid())
                    return Result::Failure(decoded.m_ErrorMessage);
                build.m_Fallback = BuildTexture(*decoded.m_LoadedAsset.m_Texture, index, build.m_Pages, stop);
            }
            else if (type == AssetType::StaticMesh)
            {
                const auto decoded = LoadAntMeshBytes(source);
                if (!decoded.IsValid())
                    return Result::Failure(decoded.GetErrorMessage());
                const auto fallback = BuildVirtualGeometry(decoded.GetAsset(), index, build.m_Pages, stop);
                const auto fallbackBytes = static_cast<std::uint64_t>(fallback.GetVertexCount()) * AntMeshBinaryVertexBytes +
                    static_cast<std::uint64_t>(fallback.GetIndexCount()) * sizeof(std::uint32_t);
                auto bytes = fallbackBytes >= BinaryFallbackThreshold ? SaveBinaryRigidAntMesh(fallback) : SaveAntMesh(fallback);
                if (!bytes)
                    return Result::Failure(bytes.GetError());
                build.m_Fallback = std::move(bytes.GetValue());
            }
            else
                return Result::Failure("unsupported virtual asset type");
            build.m_Index = SaveIndex(index);
            return Result::Success(std::move(build));
        }
        catch (const std::exception& error)
        {
            return Result::Failure(error.what());
        }
    }

    Ant::Result<VirtualAssetIndex, std::string> LoadVirtualAssetIndex(
        AssetType type, std::string_view bytes, const std::filesystem::path& payload)
    {
        using Result = Ant::Result<VirtualAssetIndex, std::string>;
        try
        {
            IndexReader reader{bytes};
            const auto magic = reader.Take(Magic.size());
            const bool nested = magic == GeometryHierarchyMagic;
            const bool grouped = (magic == GroupedGeometryMagic || nested) && type == AssetType::StaticMesh;
            if (magic != Magic && !grouped)
                return Result::Failure("unsupported virtual asset index");
            const auto count = reader.ReadUInt();
            if (count == 0 || count > MaximumPages || count > reader.m_Bytes.size() / 36)
                return Result::Failure("invalid virtual asset page count");
            VirtualAssetIndex index{.m_Type = type, .m_PayloadFile = payload};
            std::uint64_t offset = 0;
            for (std::uint32_t p = 0; p < count; ++p)
            {
                const auto size = reader.ReadUInt();
                if (size == 0 || (type == AssetType::Texture && size != VirtualTileBytes) ||
                    (type == AssetType::StaticMesh && size > (VirtualVertexFloatCount + 1) * VirtualClusterVertices * 4))
                    return Result::Failure("invalid virtual page size");
                VirtualPage page{.m_Offset = offset, .m_Size = size};
                const auto digest = reader.Take(page.m_Digest.size());
                std::memcpy(page.m_Digest.data(), digest.data(), digest.size());
                index.m_Pages.push_back(page);
                offset += size;
            }
            if (type == AssetType::Texture)
                LoadTextureIndex(reader, index);
            else if (type == AssetType::StaticMesh)
            {
                LoadGeometryIndex(reader, index);
                if (grouped)
                    LoadGeometryGroups(reader, index, nested);
            }
            else
                return Result::Failure("unsupported virtual asset type");
            if (!reader.m_Bytes.empty())
                return Result::Failure("trailing virtual asset index bytes");
            if (!payload.empty() && std::filesystem::file_size(payload) != offset)
                return Result::Failure("virtual asset payload size disagrees with its index");
            return Result::Success(std::move(index));
        }
        catch (const std::exception& error)
        {
            return Result::Failure(error.what());
        }
    }

    Ant::Result<std::string, std::string> VirtualAssetIndex::ReadPage(std::uint32_t number) const
    {
        std::ifstream file(m_PayloadFile, std::ios::binary);
        return ReadPage(number, file);
    }

    Ant::Result<std::string, std::string> VirtualAssetIndex::ReadPage(std::uint32_t number, std::istream& file) const
    {
        using Result = Ant::Result<std::string, std::string>;
        if (number >= m_Pages.size())
            return Result::Failure("virtual page is outside the index");
        const auto& page = m_Pages[number];
        std::string bytes(page.m_Size, '\0');
        file.clear();
        if (!file || !file.seekg(static_cast<std::streamoff>(page.m_Offset)) ||
            !file.read(bytes.data(), static_cast<std::streamsize>(bytes.size())))
            return Result::Failure("could not read virtual page " + std::to_string(number));
        if (Ant::ComputeSha256(std::as_bytes(std::span(bytes))) != page.m_Digest)
            return Result::Failure("virtual page checksum mismatch at page " + std::to_string(number));
        if (m_Type == AssetType::StaticMesh)
        {
            const auto vertexWords = page.m_VertexCount * VirtualVertexFloatCount;
            IndexReader words{bytes};
            for (std::uint32_t word = 0; word < vertexWords; ++word)
                if (!std::isfinite(std::bit_cast<float>(words.ReadUInt())))
                    return Result::Failure("non-finite vertex in virtual page " + std::to_string(number));
            while (!words.m_Bytes.empty())
                if (words.ReadUInt() >= page.m_VertexCount)
                    return Result::Failure("out-of-range triangle in virtual page " + std::to_string(number));
        }
        return Result::Success(std::move(bytes));
    }
}
