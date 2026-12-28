#include "HeightfieldAsset.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <utility>

namespace Ant::Asset
{
    namespace
    {
        using HeightfieldResult = Ant::Result<HeightfieldAsset, std::string>;
        using Ant::Math::Vector3d;

        static_assert(sizeof(double) == sizeof(std::uint64_t) &&
            std::numeric_limits<double>::is_iec559);

        constexpr std::size_t HeaderBytes = AntHeightfieldHeader.size() +
            2 * sizeof(std::uint32_t) + 6 * sizeof(std::uint64_t);
        constexpr std::uint8_t ValidCellFlags = HeightfieldAlternateDiagonal | HeightfieldHole;

        bool HasValidDimensions(std::uint32_t width, std::uint32_t height) noexcept
        {
            return width >= 2 && height >= 2 &&
                static_cast<std::uint64_t>(width) * height <= MaxHeightfieldSamples;
        }

        double Coordinate(std::uint32_t index, double origin, double spacing) noexcept
        {
            return std::fma(static_cast<double>(index), spacing, origin);
        }

        bool ValidateAxis(std::uint32_t count, double origin, double spacing,
                          double& last, double& minStep) noexcept
        {
            if (!std::isfinite(origin) || !std::isfinite(spacing) || spacing <= 0.0)
                return false;
            last = origin;
            minStep = std::numeric_limits<double>::infinity();
            for (std::uint32_t i = 1; i < count; ++i)
            {
                const double position = Coordinate(i, origin, spacing);
                const double step = position - last;
                if (!std::isfinite(step) || step <= 0.0)
                    return false;
                minStep = std::min(minStep, step);
                last = position;
            }
            return std::isfinite(last - origin);
        }

        std::uint32_t FindCell(double value, std::uint32_t cellCount, double origin, double spacing) noexcept
        {
            // Search the represented coordinates so a shared edge remains exact even at large origins.
            std::uint32_t low = 0;
            std::uint32_t high = cellCount;
            while (low + 1 < high)
            {
                const auto middle = low + (high - low) / 2;
                if (value < Coordinate(middle, origin, spacing))
                    high = middle;
                else
                    low = middle;
            }
            return low;
        }

        template<class UInt>
        UInt ReadLittleEndian(std::string_view& bytes) noexcept
        {
            std::uint64_t value = 0;
            for (std::size_t i = 0; i < sizeof(UInt); ++i)
                value |= static_cast<std::uint64_t>(static_cast<unsigned char>(bytes[i])) << (8 * i);
            bytes.remove_prefix(sizeof(UInt));
            return static_cast<UInt>(value);
        }

        template<class UInt>
        void WriteLittleEndian(std::string& bytes, UInt value)
        {
            for (std::size_t i = 0; i < sizeof(UInt); ++i)
                bytes.push_back(static_cast<char>((static_cast<std::uint64_t>(value) >> (8 * i)) & 0xff));
        }

        Vector3d TriangleNormal(const HeightfieldTriangle& triangle) noexcept
        {
            double gradientX = 0.0;
            double gradientY = 0.0;
            for (std::size_t i = 0; i < triangle.size(); ++i)
            {
                const auto edge = triangle[(i + 1) % triangle.size()] - triangle[i];
                if (edge.Y() == 0.0)
                    gradientX = edge.Z() / edge.X();
                else if (edge.X() == 0.0)
                    gradientY = edge.Z() / edge.Y();
            }
            const auto largest = std::max({ 1.0, std::abs(gradientX), std::abs(gradientY) });
            const Vector3d normal{ -gradientX / largest, -gradientY / largest, 1.0 / largest };
            return normal.GetSafeNormal();
        }

        double TriangleHeight(const HeightfieldTriangle& triangle, double weight1, double weight2) noexcept
        {
            const auto oppositeEdgeWeight = std::min(weight1 + weight2, 1.0);
            if (oppositeEdgeWeight == 0.0)
                return triangle[0].Z();
            const auto oppositeEdgeHeight = std::lerp(triangle[1].Z(), triangle[2].Z(),
                std::clamp(weight2 / oppositeEdgeWeight, 0.0, 1.0));
            return std::lerp(triangle[0].Z(), oppositeEdgeHeight, oppositeEdgeWeight);
        }
    }

    HeightfieldAsset::HeightfieldAsset(HeightfieldData data, Ant::Math::Boxd localBounds) noexcept
        : m_Data(std::move(data)), m_LocalBounds(localBounds)
    {
    }

    HeightfieldResult HeightfieldAsset::Create(HeightfieldData data)
    {
        if (!HasValidDimensions(data.m_Width, data.m_Height))
            return HeightfieldResult::Failure("invalid .antheight grid dimensions");

        const auto sampleCount = static_cast<std::size_t>(data.m_Width) * data.m_Height;
        const auto cellCount = static_cast<std::size_t>(data.m_Width - 1) * (data.m_Height - 1);
        if (data.m_Samples.size() != sampleCount || data.m_CellFlags.size() != cellCount)
            return HeightfieldResult::Failure(".antheight sample or cell count disagrees with grid dimensions");
        if (std::ranges::any_of(data.m_CellFlags, [](std::uint8_t flags) { return (flags & ~ValidCellFlags) != 0; }))
            return HeightfieldResult::Failure("unsupported .antheight cell flags");

        double maxX = 0.0, maxY = 0.0, minDx = 0.0, minDy = 0.0;
        const auto& origin = data.m_Origin;
        const auto& spacing = data.m_Spacing;
        if (!ValidateAxis(data.m_Width, origin.X(), spacing.X(), maxX, minDx) ||
            !ValidateAxis(data.m_Height, origin.Y(), spacing.Y(), maxY, minDy) ||
            !std::isfinite(origin.Z()) || !std::isfinite(data.m_HeightScale) || data.m_HeightScale <= 0.0)
            return HeightfieldResult::Failure("invalid .antheight origin, spacing or height scale");

        const auto [minSample, maxSample] = std::ranges::minmax(data.m_Samples);
        const auto minZ = Coordinate(minSample, origin.Z(), data.m_HeightScale);
        const auto maxZ = Coordinate(maxSample, origin.Z(), data.m_HeightScale);
        if (!std::isfinite(minZ) || !std::isfinite(maxZ) ||
            !std::isfinite((maxZ - minZ) / std::min(minDx, minDy)))
            return HeightfieldResult::Failure(".antheight elevations exceed the representable grid range");

        const Ant::Math::Boxd bounds{ { origin.X(), origin.Y(), minZ }, { maxX, maxY, maxZ } };
        return HeightfieldResult::Success(HeightfieldAsset{ std::move(data), bounds });
    }

    Vector3d HeightfieldAsset::GetSamplePosition(std::uint32_t x, std::uint32_t y) const noexcept
    {
        if (x >= GetWidth() || y >= GetHeight())
            return {};
        const auto sample = m_Data.m_Samples[static_cast<std::size_t>(y) * GetWidth() + x];
        return {
            Coordinate(x, GetOrigin().X(), GetSpacing().X()),
            Coordinate(y, GetOrigin().Y(), GetSpacing().Y()),
            Coordinate(sample, GetOrigin().Z(), GetHeightScale())
        };
    }

    std::uint8_t HeightfieldAsset::GetCellFlags(std::uint32_t x, std::uint32_t y) const noexcept
    {
        return m_Data.m_CellFlags[static_cast<std::size_t>(y) * GetCellCountX() + x];
    }

    bool HeightfieldAsset::IsHole(std::uint32_t x, std::uint32_t y) const noexcept
    {
        return x >= GetCellCountX() || y >= GetCellCountY() || (GetCellFlags(x, y) & HeightfieldHole) != 0;
    }

    std::optional<HeightfieldCellTriangles> HeightfieldAsset::GetCellTriangles(
        std::uint32_t x, std::uint32_t y) const noexcept
    {
        if (IsHole(x, y))
            return std::nullopt;
        const auto a = GetSamplePosition(x, y);
        const auto b = GetSamplePosition(x + 1, y);
        const auto c = GetSamplePosition(x, y + 1);
        const auto d = GetSamplePosition(x + 1, y + 1);
        if ((GetCellFlags(x, y) & HeightfieldAlternateDiagonal) != 0)
            return HeightfieldCellTriangles{ HeightfieldTriangle{ a, b, c }, HeightfieldTriangle{ b, d, c } };
        return HeightfieldCellTriangles{ HeightfieldTriangle{ a, b, d }, HeightfieldTriangle{ a, d, c } };
    }

    std::optional<HeightfieldSurfaceSample> HeightfieldAsset::SampleLocal(Ant::Math::Vector2d xy) const noexcept
    {
        if (!std::isfinite(xy.X()) || !std::isfinite(xy.Y()) ||
            xy.X() < m_LocalBounds.Min().X() || xy.X() > m_LocalBounds.Max().X() ||
            xy.Y() < m_LocalBounds.Min().Y() || xy.Y() > m_LocalBounds.Max().Y())
            return std::nullopt;

        const auto primaryX = FindCell(xy.X(), GetCellCountX(), GetOrigin().X(), GetSpacing().X());
        const auto primaryY = FindCell(xy.Y(), GetCellCountY(), GetOrigin().Y(), GetSpacing().Y());
        const bool sharedX = primaryX > 0 && xy.X() == Coordinate(primaryX, GetOrigin().X(), GetSpacing().X());
        const bool sharedY = primaryY > 0 && xy.Y() == Coordinate(primaryY, GetOrigin().Y(), GetSpacing().Y());
        for (std::uint32_t offsetY = 0; offsetY <= static_cast<std::uint32_t>(sharedY); ++offsetY)
        {
            for (std::uint32_t offsetX = 0; offsetX <= static_cast<std::uint32_t>(sharedX); ++offsetX)
            {
                const auto x = primaryX - offsetX;
                const auto y = primaryY - offsetY;
                const auto triangles = GetCellTriangles(x, y);
                if (!triangles)
                    continue;

                const auto& first = (*triangles)[0];
                const auto x0 = first[0].X();
                const auto x1 = first[1].X();
                const auto y0 = first[0].Y();
                const auto y1 = first[2].Y();
                const auto u = (xy.X() - x0) / (x1 - x0);
                const auto v = (xy.Y() - y0) / (y1 - y0);
                const bool alternate = (GetCellFlags(x, y) & HeightfieldAlternateDiagonal) != 0;
                const bool second = alternate ? u > 1.0 - v : v > u;
                const auto triangleIndex = static_cast<std::uint32_t>(second);
                const auto& triangle = (*triangles)[triangleIndex];
                // The first and second weights correspond to vertices 1 and 2 of the chosen triangle.
                double weight1 = u;
                double weight2 = v;
                if (alternate && second)
                {
                    weight1 = u - (1.0 - v);
                    weight2 = 1.0 - u;
                }
                else if (!alternate && second)
                    weight2 = v - u;
                else if (!alternate)
                    weight1 = u - v;
                return HeightfieldSurfaceSample{
                    .m_Position = { xy.X(), xy.Y(), TriangleHeight(triangle, weight1, weight2) },
                    .m_Normal = TriangleNormal(triangle),
                    .m_CellX = x,
                    .m_CellY = y,
                    .m_TriangleIndex = triangleIndex,
                };
            }
        }
        return std::nullopt;
    }

    std::string SaveAntHeightfield(const HeightfieldAsset& heightfield)
    {
        const auto& data = heightfield.m_Data;
        std::string bytes(AntHeightfieldHeader);
        bytes.reserve(HeaderBytes + data.m_Samples.size() * sizeof(std::uint16_t) + data.m_CellFlags.size());
        WriteLittleEndian(bytes, data.m_Width);
        WriteLittleEndian(bytes, data.m_Height);
        for (const auto value : { data.m_Origin.X(), data.m_Origin.Y(), data.m_Origin.Z(),
            data.m_Spacing.X(), data.m_Spacing.Y(), data.m_HeightScale })
            WriteLittleEndian(bytes, std::bit_cast<std::uint64_t>(value));
        for (const auto sample : data.m_Samples)
            WriteLittleEndian(bytes, sample);
        bytes.append(reinterpret_cast<const char*>(data.m_CellFlags.data()), data.m_CellFlags.size());
        return bytes;
    }

    HeightfieldResult LoadAntHeightfield(std::string_view bytes)
    {
        if (bytes.size() < HeaderBytes || bytes.size() > MaxAntHeightfieldBytes ||
            !bytes.starts_with(AntHeightfieldHeader))
            return HeightfieldResult::Failure("invalid .antheight header, size or version");
        bytes.remove_prefix(AntHeightfieldHeader.size());

        HeightfieldData data;
        data.m_Width = ReadLittleEndian<std::uint32_t>(bytes);
        data.m_Height = ReadLittleEndian<std::uint32_t>(bytes);
        if (!HasValidDimensions(data.m_Width, data.m_Height))
            return HeightfieldResult::Failure("invalid .antheight grid dimensions");
        const auto sampleCount = static_cast<std::size_t>(data.m_Width) * data.m_Height;
        const auto cellCount = static_cast<std::size_t>(data.m_Width - 1) * (data.m_Height - 1);
        if (bytes.size() != 6 * sizeof(std::uint64_t) + sampleCount * sizeof(std::uint16_t) + cellCount)
            return HeightfieldResult::Failure(".antheight file size disagrees with grid dimensions");

        const auto readDouble = [&bytes] { return std::bit_cast<double>(ReadLittleEndian<std::uint64_t>(bytes)); };
        data.m_Origin = { readDouble(), readDouble(), readDouble() };
        data.m_Spacing = { readDouble(), readDouble() };
        data.m_HeightScale = readDouble();
        data.m_Samples.resize(sampleCount);
        for (auto& sample : data.m_Samples)
            sample = ReadLittleEndian<std::uint16_t>(bytes);
        const auto* flags = reinterpret_cast<const std::uint8_t*>(bytes.data());
        data.m_CellFlags.assign(flags, flags + cellCount);
        return HeightfieldAsset::Create(std::move(data));
    }
}
