#include <Ant/Math/Noise.h>
#include <Ant/Math/Vector.h>

#include <catch_amalgamated.hpp>

TEST_CASE("Perlin noise helpers are deterministic and bounded", "[Math][Noise]")
{
    const float oneA = Ant::Math::PerlinNoise1D(0.35f);
    const float oneB = Ant::Math::PerlinNoise1D(0.35f);
    CHECK(oneA == Catch::Approx(oneB));
    CHECK(oneA >= -1.0f);
    CHECK(oneA <= 1.0f);
    CHECK(Ant::Math::PerlinNoise1D(0.0f) == Catch::Approx(0.0f));

    const float twoA = Ant::Math::PerlinNoise2D(Ant::Math::Vector2(0.25, 0.5));
    const float twoB = Ant::Math::PerlinNoise2D(Ant::Math::Vector2(0.25, 0.5));
    CHECK(twoA == Catch::Approx(twoB));
    CHECK(twoA >= -1.0f);
    CHECK(twoA <= 1.0f);

    const float threeA = Ant::Math::PerlinNoise3D(Ant::Math::Vector3(1.25, -0.5, 2.0));
    const float threeB = Ant::Math::PerlinNoise3D(Ant::Math::Vector3(1.25, -0.5, 2.0));
    CHECK(threeA == Catch::Approx(threeB));
    CHECK(threeA >= -1.0f);
    CHECK(threeA <= 1.0f);
}
