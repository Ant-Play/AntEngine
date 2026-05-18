#include <Ant/Math/PrecisionCast.h>

#include <catch_amalgamated.hpp>

TEST_CASE("PrecisionCast widens float vectors explicitly", "[Math][PrecisionCast]")
{
    const Ant::Math::Vector3f value(1.25f, -2.5f, 3.75f);
    const Ant::Math::Vector3d widened = Ant::Math::ToVector3d(value);

    CHECK(widened.X() == Catch::Approx(1.25));
    CHECK(widened.Y() == Catch::Approx(-2.5));
    CHECK(widened.Z() == Catch::Approx(3.75));
}

TEST_CASE("PrecisionCast narrows double vectors explicitly", "[Math][PrecisionCast]")
{
    const Ant::Math::Vector4d value(1.25, -2.5, 3.75, -4.5);
    const Ant::Math::Vector4f narrowed = Ant::Math::ToVector4f(value);

    CHECK(narrowed.X() == Catch::Approx(1.25f));
    CHECK(narrowed.Y() == Catch::Approx(-2.5f));
    CHECK(narrowed.Z() == Catch::Approx(3.75f));
    CHECK(narrowed.W() == Catch::Approx(-4.5f));
}

TEST_CASE("PrecisionCast widens float matrices explicitly", "[Math][PrecisionCast]")
{
    const Ant::Math::Matrix4x4f matrix(
        1.0f, 2.0f, 3.0f, 4.0f,
        5.0f, 6.0f, 7.0f, 8.0f,
        9.0f, 10.0f, 11.0f, 12.0f,
        13.0f, 14.0f, 15.0f, 16.0f);
    const Ant::Math::Matrix4x4d widened = Ant::Math::ToMatrix4x4d(matrix);

    CHECK(widened.At(0, 0) == Catch::Approx(1.0));
    CHECK(widened.At(2, 3) == Catch::Approx(12.0));
    CHECK(widened.At(3, 2) == Catch::Approx(15.0));
}

TEST_CASE("PrecisionCast narrows double matrices explicitly", "[Math][PrecisionCast]")
{
    const Ant::Math::Matrix4x4d matrix(
        1.0, 2.0, 3.0, 4.0,
        5.0, 6.0, 7.0, 8.0,
        9.0, 10.0, 11.0, 12.0,
        13.0, 14.0, 15.0, 16.0);
    const Ant::Math::Matrix4x4f narrowed = Ant::Math::ToMatrix4x4f(matrix);

    CHECK(narrowed.At(0, 0) == Catch::Approx(1.0f));
    CHECK(narrowed.At(2, 3) == Catch::Approx(12.0f));
    CHECK(narrowed.At(3, 2) == Catch::Approx(15.0f));
}
