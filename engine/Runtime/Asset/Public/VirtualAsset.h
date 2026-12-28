#pragma once

#include "AssetType.h"
#include "Cryptography/Sha256.h"
#include "Misc/Result.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <span>
#include <stop_token>
#include <string>
#include <vector>

namespace Ant::Asset
{
    inline constexpr int VirtualAssetVersion = 1;
    inline constexpr std::uint32_t VirtualTileSize = 64;
    inline constexpr std::uint32_t VirtualTileBorder = 4;
    inline constexpr std::uint32_t VirtualTileExtent = VirtualTileSize + 2 * VirtualTileBorder;
    inline constexpr std::uint32_t VirtualTileBytes = VirtualTileExtent * VirtualTileExtent * 4;
    inline constexpr std::uint32_t VirtualClusterTriangles = 96;
    inline constexpr std::uint32_t VirtualGeometryGroupClusters = 16;
    inline constexpr std::uint32_t VirtualGeometryGroupLevels = 8;
    inline constexpr std::uint32_t VirtualClusterVertices = 3 * VirtualClusterTriangles;
    inline constexpr std::uint32_t VirtualVertexFloatCount = 12;

    struct VirtualPage final
    {
        std::uint64_t m_Offset = 0;
        std::uint32_t m_Size = 0;
        Ant::Sha256Digest m_Digest{};
        std::uint32_t m_VertexCount = 0;
    };

    struct VirtualTextureMip final
    {
        std::uint32_t m_Width = 0;
        std::uint32_t m_Height = 0;
        std::uint32_t m_FirstPage = 0;
    };

    struct VirtualGeometryLod final
    {
        std::uint32_t m_Page = 0;
        std::uint32_t m_VertexCount = 0;
        std::uint32_t m_IndexCount = 0;
        float m_Error = 0;
    };

    struct VirtualGeometryCluster final
    {
        std::array<float, 3> m_Min{}, m_Max{};
        std::uint32_t m_Section = 0;
        // Coarsest first. A cut uses exactly one LOD per cluster, with identical boundary edges.
        std::vector<VirtualGeometryLod> m_Lods;
    };

    struct VirtualGeometryGroup final
    {
        std::uint32_t m_FirstCluster = 0;
        std::uint32_t m_ClusterCount = 0;
        std::uint32_t m_FirstIndex = 0;
        std::uint32_t m_IndexCount = 0;
        float m_Error = 0;
        std::uint32_t m_Level = 1;
    };

    struct VirtualAssetIndex final
    {
        AssetType m_Type = AssetType::Unknown;
        std::filesystem::path m_PayloadFile;
        std::vector<VirtualPage> m_Pages;
        // The fallback texture is the ordinary packed mip tail.
        std::vector<VirtualTextureMip> m_TextureMips;
        std::vector<VirtualGeometryCluster> m_GeometryClusters;
        // Postorder. Group alternatives index the ordinary fallback vertex buffer.
        std::vector<VirtualGeometryGroup> m_GeometryGroups;
        std::vector<std::uint32_t> m_GeometryGroupIndices;
        // Derived at load. Hundreds of references can share one hierarchy.
        std::uint64_t m_DetailTriangles = 0;
        float m_MaxResidentError = 0;

        [[nodiscard]] Ant::Result<std::string, std::string> ReadPage(std::uint32_t page) const;
        // A batch may borrow its own stream. Each page is independently range- and digest-checked.
        [[nodiscard]] Ant::Result<std::string, std::string> ReadPage(std::uint32_t page, std::istream& stream) const;
    };

    struct VirtualAssetBuild final
    {
        std::string m_Fallback;
        std::string m_Index;
        std::string m_Pages;
    };

    [[nodiscard]] Ant::Result<VirtualAssetBuild, std::string> BuildVirtualAsset(
        AssetType type, std::string_view source, std::stop_token stop = {});
    [[nodiscard]] Ant::Result<VirtualAssetIndex, std::string> LoadVirtualAssetIndex(
        AssetType type, std::string_view bytes, const std::filesystem::path& payload);
}
