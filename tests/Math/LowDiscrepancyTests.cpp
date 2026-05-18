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
