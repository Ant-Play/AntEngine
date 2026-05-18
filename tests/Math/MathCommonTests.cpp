#include <Ant/Math/MathCommon.h>

#include <catch_amalgamated.hpp>

#include <limits>

TEST_CASE("MathCommon converts between degrees and radians", "[Math][MathCommon]")
{
    CHECK(Ant::Math::Pi == Catch::Approx(3.14159265f));
    CHECK(Ant::Math::TwoPi == Catch::Approx(6.28318531f));
    CHECK(Ant::Math::HalfPi == Catch::Approx(1.57079633f));

    CHECK(Ant::Math::ToRadians(180.0f) == Catch::Approx(Ant::Math::Pi));
    CHECK(Ant::Math::ToRadians(90.0f) == Catch::Approx(Ant::Math::HalfPi));
    CHECK(Ant::Math::ToDegrees(Ant::Math::Pi) == Catch::Approx(180.0f));
    CHECK(Ant::Math::ToDegrees(Ant::Math::HalfPi) == Catch::Approx(90.0f));
}

TEST_CASE("MathCommon clamps and selects scalar values", "[Math][MathCommon]")
{
    CHECK(Ant::Math::Clamp(5, 0, 10) == 5);
    CHECK(Ant::Math::Clamp(-2, 0, 10) == 0);
    CHECK(Ant::Math::Clamp(12, 0, 10) == 10);

    CHECK(Ant::Math::Min(2, -7) == -7);
    CHECK(Ant::Math::Max(2, -7) == 2);
    CHECK(Ant::Math::Abs(-12) == 12);
    CHECK(Ant::Math::Abs(std::numeric_limits<int>::min()) == std::numeric_limits<int>::max());
    CHECK(Ant::Math::Abs(3.5f) == Catch::Approx(3.5f));
}

TEST_CASE("MathCommon interpolates numeric values", "[Math][MathCommon]")
{
    CHECK(Ant::Math::Lerp(10.0f, 20.0f, 0.0f) == Catch::Approx(10.0f));
    CHECK(Ant::Math::Lerp(10.0f, 20.0f, 0.25f) == Catch::Approx(12.5f));
    CHECK(Ant::Math::Lerp(10.0f, 20.0f, 1.0f) == Catch::Approx(20.0f));
    CHECK(Ant::Math::Lerp(10, 20, 0.5f) == Catch::Approx(15.0f));
    CHECK(Ant::Math::Lerp(
              std::numeric_limits<int>::max(),
              std::numeric_limits<int>::min(),
              0.5f) == Catch::Approx(-0.5f));
}

TEST_CASE("MathCommon compares nearly equal floats", "[Math][MathCommon]")
{
    CHECK(Ant::Math::IsNearlyEqual(1.0f, 1.0f + (Ant::Math::KindaSmallNumber * 0.5f)));
    CHECK_FALSE(Ant::Math::IsNearlyEqual(1.0f, 1.0f + (Ant::Math::KindaSmallNumber * 2.0f)));
    CHECK(Ant::Math::IsNearlyEqual(1.0f, 1.01f, 0.02f));
}

TEST_CASE("MathCommon detects nearly zero floats", "[Math][MathCommon]")
{
    CHECK(Ant::Math::IsNearlyZero(Ant::Math::KindaSmallNumber * 0.5f));
    CHECK(Ant::Math::IsNearlyZero(-Ant::Math::KindaSmallNumber * 0.5f));
    CHECK_FALSE(Ant::Math::IsNearlyZero(Ant::Math::KindaSmallNumber * 2.0f));
}
