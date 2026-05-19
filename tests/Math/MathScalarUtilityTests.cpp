#include <Ant/Math/MathCommon.h>

#include <catch_amalgamated.hpp>

#include <cmath>
#include <limits>

TEST_CASE("Math scalar helpers cover common UE utility functions", "[Math][Scalar]")
{
    CHECK(Ant::Math::GreatestCommonDivisor(54, 24) == 6);
    CHECK(Ant::Math::GreatestCommonDivisor(-12, 18) == 6);
    CHECK(Ant::Math::LeastCommonMultiplier(21, 6) == 42);
    CHECK(Ant::Math::LeastCommonMultiplier(0, 12) == 0);

    CHECK(Ant::Math::Square(5) == 25);
    CHECK(Ant::Math::Cube(-3) == -27);

    CHECK(Ant::Math::DivideAndRoundUp(10, 3) == 4);
    CHECK(Ant::Math::DivideAndRoundDown(10, 3) == 3);
    CHECK(Ant::Math::DivideAndRoundNearest(10, 3) == 3);
    CHECK(Ant::Math::DivideAndRoundNearest(11, 3) == 4);
}

TEST_CASE("Math rounding helpers expose explicit tie behavior", "[Math][Scalar]")
{
    CHECK(Ant::Math::RoundHalfToEven(2.5f) == Catch::Approx(2.0f));
    CHECK(Ant::Math::RoundHalfToEven(3.5) == Catch::Approx(4.0));
    CHECK(Ant::Math::RoundHalfToEven(-2.5) == Catch::Approx(-2.0));

    CHECK(Ant::Math::RoundHalfFromZero(0.5f) == Catch::Approx(1.0f));
    CHECK(Ant::Math::RoundHalfFromZero(-0.5) == Catch::Approx(-1.0));

    CHECK(Ant::Math::RoundHalfToZero(0.5f) == Catch::Approx(0.0f));
    CHECK(Ant::Math::RoundHalfToZero(-0.5) == Catch::Approx(0.0));

    CHECK(Ant::Math::RoundFromZero(0.1f) == Catch::Approx(1.0f));
    CHECK(Ant::Math::RoundFromZero(-0.1) == Catch::Approx(-1.0));
    CHECK(Ant::Math::RoundToZero(1.9f) == Catch::Approx(1.0f));
    CHECK(Ant::Math::RoundToZero(-1.9) == Catch::Approx(-1.0));
}

TEST_CASE("Math comparison and selection helpers match UE semantics", "[Math][Scalar]")
{
    CHECK(Ant::Math::IsWithin(5, 1, 6));
    CHECK_FALSE(Ant::Math::IsWithin(6, 1, 6));
    CHECK(Ant::Math::IsWithinInclusive(6, 1, 6));

    const float next = std::nextafter(1.0f, 2.0f);
    CHECK(Ant::Math::IsNearlyEqualByULP(1.0f, next, 1));
    CHECK_FALSE(Ant::Math::IsNearlyEqualByULP(1.0f, std::numeric_limits<float>::quiet_NaN()));
    CHECK(Ant::Math::IsNearlyEqualByULP(std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity()));

    CHECK(Ant::Math::FloatSelect(0.0f, 7.0f, -7.0f) == Catch::Approx(7.0f));
    CHECK(Ant::Math::FloatSelect(-0.25, 7.0, -7.0) == Catch::Approx(-7.0));

    CHECK(Ant::Math::Sign(42) == 1);
    CHECK(Ant::Math::Sign(-0.5) == -1.0);
    CHECK(Ant::Math::Sign(0.0f) == 0.0f);
}
