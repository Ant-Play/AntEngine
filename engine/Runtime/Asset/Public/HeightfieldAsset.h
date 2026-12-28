#pragma once

#include "Math/Geometry.h"
#include "Misc/Result.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Asset
{
    inline constexpr int AntHeightfieldVersion = 1;
    inline constexpr std::string_view AntHeightfieldHeader = "ANTHEIGHT 1\n";
    inline constexpr std::size_t MaxHeightfieldSamples = 16 * 1024 * 1024;
    inline constexpr std::size_t MaxAntHeightfieldBytes =
        AntHeightfieldHeader.size() + 56 + 3 * MaxHeightfieldSamples;
    // The default diagonal connects (x, y) and (x+1, y+1).
    // The alternate diagonal connects (x+1, y) and (x, y+1).
    inline constexpr std::uint8_t HeightfieldAlternateDiagonal = 1u << 0;
    inline constexpr std::uint8_t HeightfieldHole = 1u << 1;

    struct HeightfieldData final
    {
        std::uint32_t m_Width = 0;
        std::uint32_t m_Height = 0;
        // XY is the first vertex. Z is the elevation at a sample value of zero.
        Ant::Math::Vector3d m_Origin;
        Ant::Math::Vector2d m_Spacing;
        double m_HeightScale = 0.0;
        std::vector<std::uint16_t> m_Samples;
        std::vector<std::uint8_t> m_CellFlags;
    };

    struct HeightfieldSurfaceSample final
    {
        Ant::Math::Vector3d m_Position;
        Ant::Math::Vector3d m_Normal;
        std::uint32_t m_CellX = 0;
        std::uint32_t m_CellY = 0;
        std::uint32_t m_TriangleIndex = 0;
    };

    using HeightfieldTriangle = std::array<Ant::Math::Vector3d, 3>;
    using HeightfieldCellTriangles = std::array<HeightfieldTriangle, 2>;

    // The finest CPU height samples live here independently of render geometry and render LOD.
    class HeightfieldAsset final
    {
    public:
        [[nodiscard]] static Ant::Result<HeightfieldAsset, std::string> Create(HeightfieldData data);

        [[nodiscard]] std::uint32_t GetWidth() const noexcept { return m_Data.m_Width; }
        [[nodiscard]] std::uint32_t GetHeight() const noexcept { return m_Data.m_Height; }
        [[nodiscard]] std::uint32_t GetCellCountX() const noexcept { return GetWidth() - 1; }
        [[nodiscard]] std::uint32_t GetCellCountY() const noexcept { return GetHeight() - 1; }
        [[nodiscard]] const Ant::Math::Vector3d& GetOrigin() const noexcept { return m_Data.m_Origin; }
        [[nodiscard]] const Ant::Math::Vector2d& GetSpacing() const noexcept { return m_Data.m_Spacing; }
        [[nodiscard]] double GetHeightScale() const noexcept { return m_Data.m_HeightScale; }
        // Conservative vertex bounds include inactive cells.
        [[nodiscard]] const Ant::Math::Boxd& GetLocalBounds() const noexcept { return m_LocalBounds; }

        // Sample indices must be within the vertex grid.
        [[nodiscard]] Ant::Math::Vector3d GetSamplePosition(std::uint32_t x, std::uint32_t y) const noexcept;
        [[nodiscard]] bool IsHole(std::uint32_t x, std::uint32_t y) const noexcept;
        // Holes and out-of-range cells have no triangles. Winding is counterclockwise from +Z.
        [[nodiscard]] std::optional<HeightfieldCellTriangles> GetCellTriangles(
            std::uint32_t x, std::uint32_t y) const noexcept;
        // Shared edges include the surface of either adjacent solid cell.
        [[nodiscard]] std::optional<HeightfieldSurfaceSample> SampleLocal(Ant::Math::Vector2d xy) const noexcept;

    private:
        friend std::string SaveAntHeightfield(const HeightfieldAsset& heightfield);

        HeightfieldAsset(HeightfieldData data, Ant::Math::Boxd localBounds) noexcept;
        [[nodiscard]] std::uint8_t GetCellFlags(std::uint32_t x, std::uint32_t y) const noexcept;

        HeightfieldData m_Data;
        Ant::Math::Boxd m_LocalBounds;
    };

    // V1 uses the ASCII header, then little-endian width/height (u32), XYZ origin,
    // XY spacing and height scale (IEEE binary64), row-major u16 samples and u8 cell flags.
    [[nodiscard]] std::string SaveAntHeightfield(const HeightfieldAsset& heightfield);
    [[nodiscard]] Ant::Result<HeightfieldAsset, std::string> LoadAntHeightfield(std::string_view bytes);
}
