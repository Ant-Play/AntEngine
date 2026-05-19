#include <Ant/Math/LowDiscrepancy.h>
#include <Ant/Math/IntVector.h>

#include <catch_amalgamated.hpp>

#include <cstdint>

namespace
{
    bool IsNearlyEqual(const Ant::Math::Vector2& lhs, const Ant::Math::Vector2& rhs, double tolerance = 0.000001)
    {
        return lhs.IsNearlyEqual(rhs, tolerance);
    }

    bool IsNearlyEqual(const Ant::Math::Vector3& lhs, const Ant::Math::Vector3& rhs, double tolerance = 0.000001)
    {
        return lhs.IsNearlyEqual(rhs, tolerance);
    }
}

TEST_CASE("Sobol spatial 2D supports cell-aware evaluation and incremental next", "[Math][Sobol]")
{
    const std::uint32_t cellBits = 3u;
    const Ant::Math::IntPoint cell(5, 7);
    const Ant::Math::IntPoint seed(0x123456, 0x654321);

    Ant::Math::Vector2 previous = Ant::Math::SobolCell2D(0u, cellBits, cell, seed);
    CHECK(previous.X() >= 0.0);
    CHECK(previous.X() < static_cast<double>(1u << cellBits));
    CHECK(previous.Y() >= 0.0);
    CHECK(previous.Y() < static_cast<double>(1u << cellBits));

    for (std::uint32_t index = 1u; index < 32u; ++index)
    {
        const Ant::Math::Vector2 next = Ant::Math::NextSobolCell2D(index, cellBits, previous);
        CHECK(IsNearlyEqual(next, Ant::Math::SobolCell2D(index, cellBits, cell, seed)));
        previous = next;
    }
}

TEST_CASE("Sobol spatial 2D masks cell and seed inputs like UE", "[Math][Sobol]")
{
    const std::uint32_t cellBits = 4u;
    const Ant::Math::IntPoint cell(2, 9);
    const Ant::Math::IntPoint wrappedCell(2 + (1 << cellBits), 9 + (3 << cellBits));
    const Ant::Math::IntPoint seed(0x00abcdef, 0x00123456);
    const Ant::Math::IntPoint highSeed(0x11abcdef, 0x22123456);

    CHECK(IsNearlyEqual(
        Ant::Math::SobolCell2D(13u, cellBits, cell, seed),
        Ant::Math::SobolCell2D(13u, cellBits, wrappedCell, highSeed)));
}

TEST_CASE("Sobol spatial 3D supports cell-aware evaluation and incremental next", "[Math][Sobol]")
{
    const std::uint32_t cellBits = 2u;
    const Ant::Math::IntVector3 cell(1, 2, 3);
    const Ant::Math::IntVector3 seed(0x00fedcba, 0x0013579b, 0x002468ac);

    Ant::Math::Vector3 previous = Ant::Math::SobolCell3D(0u, cellBits, cell, seed);
    CHECK(previous.X() >= 0.0);
    CHECK(previous.X() < static_cast<double>(1u << cellBits));
    CHECK(previous.Y() >= 0.0);
    CHECK(previous.Y() < static_cast<double>(1u << cellBits));
    CHECK(previous.Z() >= 0.0);
    CHECK(previous.Z() < static_cast<double>(1u << cellBits));

    for (std::uint32_t index = 1u; index < 32u; ++index)
    {
        const Ant::Math::Vector3 next = Ant::Math::NextSobolCell3D(index, cellBits, previous);
        CHECK(IsNearlyEqual(next, Ant::Math::SobolCell3D(index, cellBits, cell, seed)));
        previous = next;
    }
}

TEST_CASE("Sobol spatial 3D clamps cell bit count to supported UE table range", "[Math][Sobol]")
{
    const Ant::Math::IntVector3 cell(1025, 2049, 4097);
    const Ant::Math::IntVector3 seed(0x00fedcba, 0x0013579b, 0x002468ac);

    CHECK(IsNearlyEqual(
        Ant::Math::SobolCell3D(9u, 11u, cell, seed),
        Ant::Math::SobolCell3D(9u, Ant::Math::MaxSobolCell3DBits, cell, seed)));
}

TEST_CASE("Sobol GPU spatial seed matches UE fixed 4-bit masks", "[Math][Sobol]")
{
    CHECK(Ant::Math::ComputeSobolGPUSpatialSeed(0, 0, 0u) == 0x0000u);
    CHECK(Ant::Math::ComputeSobolGPUSpatialSeed(1, 0, 0u) == 0xf68eu);
    CHECK(Ant::Math::ComputeSobolGPUSpatialSeed(0, 1, 0u) == 0x94c4u);
    CHECK(Ant::Math::ComputeSobolGPUSpatialSeed(3, 5, 0u) == static_cast<std::uint16_t>(0xf68e ^ 0x8e56 ^ 0x94c4 ^ 0xfb57));
    CHECK(Ant::Math::ComputeSobolGPUSpatialSeed(1, 0, 1u) == 0x4414u);
    CHECK(Ant::Math::ComputeSobolGPUSpatialSeed(0, 1, 1u) == 0xa28au);
}
