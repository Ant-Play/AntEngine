#include <Ant/Math/LowDiscrepancy.h>

#include <catch_amalgamated.hpp>

#include <cstdint>

TEST_CASE("LowDiscrepancy computes Halton and Van der Corput values", "[Math][LowDiscrepancy]")
{
    CHECK(Ant::Math::VanDerCorput(0u, 2u) == Catch::Approx(0.0f));
    CHECK(Ant::Math::VanDerCorput(1u, 2u) == Catch::Approx(0.5f));
    CHECK(Ant::Math::VanDerCorput(2u, 2u) == Catch::Approx(0.25f));
    CHECK(Ant::Math::VanDerCorput(3u, 2u) == Catch::Approx(0.75f));
    CHECK(Ant::Math::Halton(1u, 3u) == Catch::Approx(1.0f / 3.0f));
    CHECK(Ant::Math::Halton2D(3u).X() == Catch::Approx(0.75f));
    CHECK(Ant::Math::Halton2D(3u).Y() == Catch::Approx(1.0f / 9.0f));
}

TEST_CASE("LowDiscrepancy computes first Sobol2D samples", "[Math][LowDiscrepancy]")
{
    CHECK(Ant::Math::Sobol2D(0u).IsNearlyEqual(Ant::Math::Vector2(0.0f, 0.0f)));
    CHECK(Ant::Math::Sobol2D(1u).IsNearlyEqual(Ant::Math::Vector2(0.5f, 0.5f)));
    CHECK(Ant::Math::Sobol2D(2u).IsNearlyEqual(Ant::Math::Vector2(0.75f, 0.25f)));
    CHECK(Ant::Math::Sobol2D(3u).IsNearlyEqual(Ant::Math::Vector2(0.25f, 0.75f)));
    CHECK(Ant::Math::Sobol2D(4u).IsNearlyEqual(Ant::Math::Vector2(0.375f, 0.375f)));
}

TEST_CASE("LowDiscrepancy exposes multidimensional Sobol helpers", "[Math][LowDiscrepancy]")
{
    CHECK(Ant::Math::Sobol(5u, 0u) == Catch::Approx(Ant::Math::Sobol1D(5u)));
    CHECK(Ant::Math::Sobol(5u, 1u) == Catch::Approx(Ant::Math::Sobol2D(5u).Y()));

    for (std::uint32_t dimension = 0u; dimension <= 15u; ++dimension)
    {
        for (std::uint32_t index = 0u; index < 32u; ++index)
        {
            const float value = Ant::Math::Sobol(index, dimension);
            CHECK(value >= 0.0f);
            CHECK(value < 1.0f);
            CHECK(value == Catch::Approx(Ant::Math::Sobol(index, dimension)));
        }
    }

    const Ant::Math::Vector2 seeded2D = Ant::Math::Sobol2D(7u, 0x00123456u, 0x00654321u);
    const Ant::Math::Vector2 seeded2DRepeat = Ant::Math::Sobol2D(7u, 0x00123456u, 0x00654321u);
    CHECK(seeded2D.IsNearlyEqual(seeded2DRepeat));
    CHECK_FALSE(seeded2D.IsNearlyEqual(Ant::Math::Sobol2D(7u)));

    const Ant::Math::Vector3 seeded3D = Ant::Math::Sobol3D(11u, 1u, 2u, 3u);
    CHECK(seeded3D.X() >= 0.0);
    CHECK(seeded3D.X() < 1.0);
    CHECK(seeded3D.Y() >= 0.0);
    CHECK(seeded3D.Y() < 1.0);
    CHECK(seeded3D.Z() >= 0.0);
    CHECK(seeded3D.Z() < 1.0);

    float previous = Ant::Math::Sobol(0u, 3u);
    for (std::uint32_t index = 1u; index < 16u; ++index)
    {
        const float next = Ant::Math::NextSobol(index, 3u, previous);
        CHECK(next == Catch::Approx(Ant::Math::Sobol(index, 3u)));
        previous = next;
    }
}

TEST_CASE("LowDiscrepancy samples stay inside unit interval", "[Math][LowDiscrepancy]")
{
    for (std::uint32_t index = 0u; index < 64u; ++index)
    {
        const Ant::Math::Vector2 halton = Ant::Math::Halton2D(index);
        const Ant::Math::Vector2 sobol = Ant::Math::Sobol2D(index);

        CHECK(halton.X() >= 0.0f);
        CHECK(halton.X() < 1.0f);
        CHECK(halton.Y() >= 0.0f);
        CHECK(halton.Y() < 1.0f);
        CHECK(sobol.X() >= 0.0f);
        CHECK(sobol.X() < 1.0f);
        CHECK(sobol.Y() >= 0.0f);
        CHECK(sobol.Y() < 1.0f);
    }
}
