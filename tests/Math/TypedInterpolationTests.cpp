#include <Ant/Math/MathInterpolation.h>

#include <catch_amalgamated.hpp>

TEST_CASE("Typed interpolation supports Catmull-Rom spline helpers", "[Math][Interpolation]")
{
    CHECK(Ant::Math::CubicCRSplineInterp(0.0, 0.0, 1.0, 1.0, 2.0, 2.0, 3.0, 3.0, 1.5) == Catch::Approx(1.5));
    CHECK(Ant::Math::CubicCRSplineInterpSafe(0.0f, 1.0f, 10.0f, 1.0f, 20.0f, 2.0f, 30.0f, 3.0f, 1.5f) == Catch::Approx(10.0f));

    const Ant::Math::Vector3 value = Ant::Math::CubicCRSplineInterp(
        Ant::Math::Vector3(0.0, 0.0, 0.0), 0.0,
        Ant::Math::Vector3(1.0, 2.0, 3.0), 1.0,
        Ant::Math::Vector3(2.0, 4.0, 6.0), 2.0,
        Ant::Math::Vector3(3.0, 6.0, 9.0), 3.0,
        1.5);
    CHECK(value.IsNearlyEqual(Ant::Math::Vector3(1.5, 3.0, 4.5)));
}

TEST_CASE("Typed interpolation supports vector exponential and constant motion", "[Math][Interpolation]")
{
    const Ant::Math::Vector3 exp = Ant::Math::VInterpTo(
        Ant::Math::Vector3::Zero(),
        Ant::Math::Vector3(10.0, 0.0, 0.0),
        0.1,
        5.0);
    CHECK(exp.IsNearlyEqual(Ant::Math::Vector3(5.0, 0.0, 0.0)));

    const Ant::Math::Vector3 constant = Ant::Math::VInterpConstantTo(
        Ant::Math::Vector3::Zero(),
        Ant::Math::Vector3(10.0, 0.0, 0.0),
        0.25,
        8.0);
    CHECK(constant.IsNearlyEqual(Ant::Math::Vector3(2.0, 0.0, 0.0)));

    const Ant::Math::Vector2 exp2D = Ant::Math::Vector2DInterpTo(
        Ant::Math::Vector2::Zero(),
        Ant::Math::Vector2(0.0, 8.0),
        0.5,
        1.0);
    CHECK(exp2D.IsNearlyEqual(Ant::Math::Vector2(0.0, 4.0)));

    const Ant::Math::Vector2 constant2D = Ant::Math::Vector2DInterpConstantTo(
        Ant::Math::Vector2::Zero(),
        Ant::Math::Vector2(0.0, 8.0),
        0.25,
        4.0);
    CHECK(constant2D.IsNearlyEqual(Ant::Math::Vector2(0.0, 1.0)));
}

TEST_CASE("Typed interpolation supports rotator shortest-path motion", "[Math][Interpolation]")
{
    const Ant::Math::Rotator exp = Ant::Math::RInterpTo(
        Ant::Math::Rotator(0.0, 350.0, 0.0),
        Ant::Math::Rotator(0.0, 10.0, 0.0),
        0.5,
        1.0);
    CHECK(exp.Yaw() == Catch::Approx(0.0).margin(0.000001));

    const Ant::Math::Rotator constant = Ant::Math::RInterpConstantTo(
        Ant::Math::Rotator(0.0, 0.0, 0.0),
        Ant::Math::Rotator(0.0, 90.0, 0.0),
        0.1,
        30.0);
    CHECK(constant.Yaw() == Catch::Approx(3.0).margin(0.000001));
}

TEST_CASE("Typed interpolation supports quaternion motion", "[Math][Interpolation]")
{
    const Ant::Math::Quaternion identity = Ant::Math::Quaternion::Identity();
    const Ant::Math::Quaternion target = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0, 0.0, 1.0), 90.0);

    const Ant::Math::Quaternion exp = Ant::Math::QInterpTo(identity, target, 0.5, 1.0);
    const Ant::Math::Vector3 expX = exp.RotateVector(Ant::Math::Vector3(1.0, 0.0, 0.0));
    CHECK(expX.X() == Catch::Approx(0.707106).epsilon(0.00001));
    CHECK(expX.Y() == Catch::Approx(0.707106).epsilon(0.00001));

    const Ant::Math::Quaternion constant = Ant::Math::QInterpConstantTo(identity, target, 1.0, Ant::Math::ToRadians(45.0f));
    const Ant::Math::Vector3 constantX = constant.RotateVector(Ant::Math::Vector3(1.0, 0.0, 0.0));
    CHECK(constantX.X() == Catch::Approx(0.707106).epsilon(0.00001));
    CHECK(constantX.Y() == Catch::Approx(0.707106).epsilon(0.00001));
}

TEST_CASE("Typed interpolation supports linear color motion", "[Math][Interpolation]")
{
    const Ant::Math::LinearColor color = Ant::Math::CInterpTo(
        Ant::Math::LinearColor(0.0f, 0.0f, 0.0f, 0.0f),
        Ant::Math::LinearColor(1.0f, 0.5f, 0.25f, 1.0f),
        0.5f,
        1.0f);

    CHECK(color.R() == Catch::Approx(0.5f));
    CHECK(color.G() == Catch::Approx(0.25f));
    CHECK(color.B() == Catch::Approx(0.125f));
    CHECK(color.A() == Catch::Approx(0.5f));
}
