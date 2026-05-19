#include <Ant/Math/Transform.h>

#include <catch_amalgamated.hpp>

#include <limits>

namespace
{
    Ant::Math::Quaternion ZRotation(double degrees)
    {
        return Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitZ(), degrees);
    }
}

TEST_CASE("Transform blend parity validates finite TRS data", "[Math][Transform][Blend]")
{
    const Ant::Math::Transform valid(
        Ant::Math::Vector3(1.0, 2.0, 3.0),
        ZRotation(45.0),
        Ant::Math::Vector3(1.0, 2.0, 3.0));
    CHECK_FALSE(valid.ContainsNaN());
    CHECK(valid.IsValid());

    const double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(Ant::Math::Transform(Ant::Math::Vector3(nan, 0.0, 0.0), ZRotation(0.0), Ant::Math::Vector3::OneVector()).ContainsNaN());
    CHECK_FALSE(Ant::Math::Transform(Ant::Math::Vector3::ZeroVector(), Ant::Math::Quaternion(0.0, 0.0, 0.0, 2.0), Ant::Math::Vector3::OneVector()).IsValid());

    Ant::Math::Transform needsNormalize(
        Ant::Math::Vector3::ZeroVector(),
        Ant::Math::Quaternion(0.0, 0.0, 0.0, 2.0),
        Ant::Math::Vector3::OneVector());
    needsNormalize.NormalizeRotation();
    CHECK(needsNormalize.IsValid());
    CHECK(needsNormalize.GetRotation().Length() == Catch::Approx(1.0).margin(1.0e-8));

    Ant::Math::Matrix4x4 matrix = Ant::Math::Matrix4x4::Identity();
    matrix.Set(0, 0, std::numeric_limits<double>::infinity());
    CHECK(Ant::Math::Transform::FromMatrix(matrix).ContainsNaN());
}

TEST_CASE("Transform blend parity interpolates position rotation and scale", "[Math][Transform][Blend]")
{
    const Ant::Math::Transform a(
        Ant::Math::Vector3::ZeroVector(),
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Vector3::OneVector());
    const Ant::Math::Transform b(
        Ant::Math::Vector3(10.0, 20.0, 30.0),
        ZRotation(90.0),
        Ant::Math::Vector3(3.0, 5.0, 7.0));

    const Ant::Math::Transform blended = Ant::Math::Transform::Blend(a, b, 0.5);
    CHECK(blended.GetPosition().IsNearlyEqual(Ant::Math::Vector3(5.0, 10.0, 15.0), 1.0e-8));
    CHECK(blended.GetScale().IsNearlyEqual(Ant::Math::Vector3(2.0, 3.0, 4.0), 1.0e-8));
    CHECK(blended.GetRotation().RotateVector(Ant::Math::Vector3::UnitX()).IsNearlyEqual(Ant::Math::Vector3(std::sqrt(0.5), std::sqrt(0.5), 0.0), 1.0e-8));

    Ant::Math::Transform mutableBlend = a;
    mutableBlend.BlendWith(b, 0.5);
    CHECK(mutableBlend.IsNearlyEqual(blended, 1.0e-8));
}

TEST_CASE("Transform blend parity accumulates weighted TRS atoms", "[Math][Transform][Blend]")
{
    const Ant::Math::Transform source(
        Ant::Math::Vector3(10.0, 0.0, 0.0),
        ZRotation(90.0),
        Ant::Math::Vector3(3.0, 5.0, 7.0));

    Ant::Math::Transform accumulated;
    accumulated.Accumulate(source);
    CHECK(accumulated.GetPosition().IsNearlyEqual(source.GetPosition(), 1.0e-8));
    CHECK(accumulated.GetScale().IsNearlyEqual(source.GetScale(), 1.0e-8));
    CHECK(accumulated.GetRotation().IsNearlyEqual(source.GetRotation(), 1.0e-8));

    Ant::Math::Transform weighted;
    weighted.Accumulate(source, 0.5);
    CHECK(weighted.GetPosition().IsNearlyEqual(Ant::Math::Vector3(5.0, 0.0, 0.0), 1.0e-8));
    CHECK(weighted.GetScale().IsNearlyEqual(Ant::Math::Vector3(2.0, 3.0, 4.0), 1.0e-8));
    CHECK(weighted.GetRotation().RotateVector(Ant::Math::Vector3::UnitX()).IsNearlyEqual(Ant::Math::Vector3(std::sqrt(0.5), std::sqrt(0.5), 0.0), 1.0e-8));
}

TEST_CASE("Transform blend parity supports shortest rotation and additive scale accumulation", "[Math][Transform][Blend]")
{
    const Ant::Math::Quaternion yaw90 = ZRotation(90.0);
    const Ant::Math::Transform negativeDelta(
        Ant::Math::Vector3::ZeroVector(),
        Ant::Math::Quaternion(-yaw90.X(), -yaw90.Y(), -yaw90.Z(), -yaw90.W()),
        Ant::Math::Vector3::OneVector());

    Ant::Math::Transform shortest;
    shortest.AccumulateWithShortestRotation(negativeDelta, 0.5);
    CHECK(shortest.GetRotation().RotateVector(Ant::Math::Vector3::UnitX()).IsNearlyEqual(Ant::Math::Vector3(std::sqrt(0.5), std::sqrt(0.5), 0.0), 1.0e-8));

    Ant::Math::Transform additiveScale(
        Ant::Math::Vector3::ZeroVector(),
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Vector3(2.0, 2.0, 2.0));
    additiveScale.AccumulateWithAdditiveScale(
        Ant::Math::Transform(Ant::Math::Vector3::ZeroVector(), Ant::Math::Quaternion::Identity(), Ant::Math::Vector3(0.5, 1.0, 1.5)),
        0.5);
    CHECK(additiveScale.GetScale().IsNearlyEqual(Ant::Math::Vector3(2.5, 3.0, 3.5), 1.0e-8));

    Ant::Math::Transform finalAtom(
        Ant::Math::Vector3(1.0, 0.0, 0.0),
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Vector3::OneVector());
    const Ant::Math::Transform source(
        Ant::Math::Vector3(10.0, 0.0, 0.0),
        ZRotation(90.0),
        Ant::Math::Vector3(3.0, 3.0, 3.0));
    Ant::Math::Transform::BlendFromIdentityAndAccumulate(finalAtom, source, 0.5);
    CHECK(finalAtom.GetPosition().IsNearlyEqual(Ant::Math::Vector3(6.0, 0.0, 0.0), 1.0e-8));
    CHECK(finalAtom.GetScale().IsNearlyEqual(Ant::Math::Vector3(2.0, 2.0, 2.0), 1.0e-8));
    CHECK(finalAtom.GetRotation().RotateVector(Ant::Math::Vector3::UnitX()).IsNearlyEqual(Ant::Math::Vector3(std::sqrt(0.5), std::sqrt(0.5), 0.0), 1.0e-8));
}
