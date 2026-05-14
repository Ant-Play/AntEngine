#include <Ant/Math/Vector.h>

#include <catch_amalgamated.hpp>

TEST_CASE("Vector2 supports addition and dot product", "[Math][Vector2]")
{
    const Ant::Math::Vector2 a(1.0f, 2.0f);
    const Ant::Math::Vector2 b(3.0f, 4.0f);

    const Ant::Math::Vector2 sum = a + b;

    CHECK(sum.X() == Catch::Approx(4.0f));
    CHECK(sum.Y() == Catch::Approx(6.0f));
    CHECK(a.Dot(b) == Catch::Approx(11.0f));
}

TEST_CASE("Vector3 supports addition and dot product", "[Math][Vector3]")
{
    const Ant::Math::Vector3 a(1.0f, 2.0f, 3.0f);
    const Ant::Math::Vector3 b(4.0f, 5.0f, 6.0f);

    const Ant::Math::Vector3 sum = a + b;

    CHECK(sum.X() == Catch::Approx(5.0f));
    CHECK(sum.Y() == Catch::Approx(7.0f));
    CHECK(sum.Z() == Catch::Approx(9.0f));
    CHECK(a.Dot(b) == Catch::Approx(32.0f));
}

TEST_CASE("Vector4 supports addition and dot product", "[Math][Vector4]")
{
    const Ant::Math::Vector4 a(1.0f, 2.0f, 3.0f, 4.0f);
    const Ant::Math::Vector4 b(5.0f, 6.0f, 7.0f, 8.0f);

    const Ant::Math::Vector4 sum = a + b;

    CHECK(sum.X() == Catch::Approx(6.0f));
    CHECK(sum.Y() == Catch::Approx(8.0f));
    CHECK(sum.Z() == Catch::Approx(10.0f));
    CHECK(sum.W() == Catch::Approx(12.0f));
    CHECK(a.Dot(b) == Catch::Approx(70.0f));
}
