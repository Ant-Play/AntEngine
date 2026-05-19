#include <Ant/Math/MathCommon.h>

#include <catch_amalgamated.hpp>

TEST_CASE("MathCommon maps ranges using UE-style helpers", "[Math][FMath]")
{
    CHECK(Ant::Math::GetRangePct(10.0f, 20.0f, 15.0f) == Catch::Approx(0.5f));
    CHECK(Ant::Math::GetRangePct(10.0f, 20.0f, 25.0f) == Catch::Approx(1.5f));
    CHECK(Ant::Math::GetRangePct(10.0f, 10.0f, 25.0f) == Catch::Approx(0.0f));
    CHECK(Ant::Math::GetRangePctClamped(10.0f, 20.0f, 25.0f) == Catch::Approx(1.0f));

    CHECK(Ant::Math::GetRangeValue(100.0f, 200.0f, 0.25f) == Catch::Approx(125.0f));
    CHECK(Ant::Math::GetMappedRangeValueUnclamped(0.0f, 10.0f, 100.0f, 200.0f, 15.0f) == Catch::Approx(250.0f));
    CHECK(Ant::Math::GetMappedRangeValueClamped(0.0f, 10.0f, 100.0f, 200.0f, 15.0f) == Catch::Approx(200.0f));
}

TEST_CASE("MathCommon evaluates stable interpolation primitives", "[Math][FMath]")
{
    CHECK(Ant::Math::LerpStable(1000000000.0, 1000000002.0, 0.5) == Catch::Approx(1000000001.0));
    CHECK(Ant::Math::BiLerp(0.0f, 10.0f, 20.0f, 30.0f, 0.5f, 0.25f) == Catch::Approx(10.0f));
    CHECK(Ant::Math::CubicInterp(0.0f, 1.0f, 10.0f, 1.0f, 0.0f) == Catch::Approx(0.0f));
    CHECK(Ant::Math::CubicInterp(0.0f, 1.0f, 10.0f, 1.0f, 1.0f) == Catch::Approx(10.0f));
    CHECK(Ant::Math::CubicInterpDerivative(0.0f, 1.0f, 10.0f, 1.0f, 0.0f) == Catch::Approx(1.0f));
    CHECK(Ant::Math::CubicInterpSecondDerivative(0.0f, 1.0f, 10.0f, 1.0f, 0.5f) == Catch::Approx(0.0f));
}

TEST_CASE("MathCommon evaluates easing families", "[Math][FMath]")
{
    CHECK(Ant::Math::InterpEaseIn(0.0f, 10.0f, 0.5f, 2.0f) == Catch::Approx(2.5f));
    CHECK(Ant::Math::InterpEaseOut(0.0f, 10.0f, 0.5f, 2.0f) == Catch::Approx(7.5f));
    CHECK(Ant::Math::InterpEaseInOut(0.0f, 10.0f, 0.25f, 2.0f) == Catch::Approx(1.25f));
    CHECK(Ant::Math::InterpStep(0.0f, 10.0f, 0.76f, 4) == Catch::Approx(10.0f));

    CHECK(Ant::Math::InterpSinIn(0.0f, 1.0f, 0.5f) == Catch::Approx(0.292893f).epsilon(0.0001f));
    CHECK(Ant::Math::InterpSinOut(0.0f, 1.0f, 0.5f) == Catch::Approx(0.707106f).epsilon(0.0001f));
    CHECK(Ant::Math::InterpSinInOut(0.0f, 1.0f, 0.5f) == Catch::Approx(0.5f));

    CHECK(Ant::Math::InterpExpoIn(0.0f, 1.0f, 0.0f) == Catch::Approx(0.0f));
    CHECK(Ant::Math::InterpExpoOut(0.0f, 1.0f, 1.0f) == Catch::Approx(1.0f));
    CHECK(Ant::Math::InterpExpoInOut(0.0f, 1.0f, 0.5f) == Catch::Approx(0.5f));

    CHECK(Ant::Math::InterpCircularIn(0.0f, 1.0f, 0.5f) == Catch::Approx(0.133974f).epsilon(0.0001f));
    CHECK(Ant::Math::InterpCircularOut(0.0f, 1.0f, 0.5f) == Catch::Approx(0.866025f).epsilon(0.0001f));
    CHECK(Ant::Math::InterpCircularInOut(0.0f, 1.0f, 0.5f) == Catch::Approx(0.5f));
}

TEST_CASE("MathCommon interpolates over time with UE-style helpers", "[Math][FMath]")
{
    CHECK(Ant::Math::FInterpConstantTo(0.0f, 10.0f, 0.25f, 8.0f) == Catch::Approx(2.0f));
    CHECK(Ant::Math::FInterpConstantTo(9.0f, 10.0f, 0.25f, 8.0f) == Catch::Approx(10.0f));
    CHECK(Ant::Math::FInterpTo(0.0f, 10.0f, 0.25f, 2.0f) == Catch::Approx(5.0f));
    CHECK(Ant::Math::FInterpTo(0.0f, 10.0f, 0.25f, 0.0f) == Catch::Approx(10.0f));

    CHECK(Ant::Math::SmoothStep(0.0f, 10.0f, 5.0f) == Catch::Approx(0.5f));

    float value = 10.0f;
    Ant::Math::ExponentialSmoothingApprox(value, 20.0f, 0.1f, 1.0f);
    CHECK(value == Catch::Approx(10.95439f).epsilon(0.0001f));

    Ant::Math::ExponentialSmoothingApprox(value, 5.0f, 0.1f, 0.0f);
    CHECK(value == Catch::Approx(5.0f));
}
