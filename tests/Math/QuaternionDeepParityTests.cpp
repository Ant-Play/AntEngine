#include <Ant/Math/Quaternion.h>
#include <Ant/Math/Vector.h>

#include <catch_amalgamated.hpp>

#include <limits>

TEST_CASE("Quaternion deep parity detects NaN and unrotates vectors", "[Math][Quat][DeepParity]")
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK_FALSE(Ant::Math::Quaternion::Identity().ContainsNaN());
    CHECK(Ant::Math::Quaternion(0.0, nan, 0.0, 1.0).ContainsNaN());

    const Ant::Math::Quaternion yaw = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitZ(), 90.0);
    const Ant::Math::Vector3 rotated = yaw.RotateVector(Ant::Math::Vector3::UnitX());
    CHECK(yaw.UnrotateVector(rotated).IsNearlyEqual(Ant::Math::Vector3::UnitX(), 1.0e-8));
}

TEST_CASE("Quaternion deep parity measures angular distance and finds vector deltas", "[Math][Quat][DeepParity]")
{
    const Ant::Math::Quaternion identity = Ant::Math::Quaternion::Identity();
    const Ant::Math::Quaternion yaw90 = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitZ(), 90.0);
    CHECK(identity.AngularDistance(yaw90) == Catch::Approx(Ant::Math::DoublePi * 0.5).margin(1.0e-8));

    const Ant::Math::Quaternion between = Ant::Math::Quaternion::FindBetween(Ant::Math::Vector3::UnitX(), Ant::Math::Vector3::UnitY());
    CHECK(between.RotateVector(Ant::Math::Vector3::UnitX()).IsNearlyEqual(Ant::Math::Vector3::UnitY(), 1.0e-8));

    const Ant::Math::Quaternion betweenVectors = Ant::Math::Quaternion::FindBetweenVectors(Ant::Math::Vector3(4.0, 0.0, 0.0), Ant::Math::Vector3(0.0, 2.0, 0.0));
    CHECK(betweenVectors.RotateVector(Ant::Math::Vector3::UnitX()).IsNearlyEqual(Ant::Math::Vector3::UnitY(), 1.0e-8));

    const Ant::Math::Quaternion opposite = Ant::Math::Quaternion::FindBetweenNormals(Ant::Math::Vector3::UnitX(), Ant::Math::Vector3::BackwardVector());
    CHECK(opposite.RotateVector(Ant::Math::Vector3::UnitX()).IsNearlyEqual(Ant::Math::Vector3::BackwardVector(), 1.0e-8));
    CHECK(opposite.Length() == Catch::Approx(1.0).margin(1.0e-8));
}

TEST_CASE("Quaternion deep parity supports log exp and squad interpolation", "[Math][Quat][DeepParity]")
{
    const Ant::Math::Quaternion a = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitZ(), 10.0);
    const Ant::Math::Quaternion b = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitZ(), 70.0);
    CHECK(a.Log().Exp().IsNearlyEqual(a, 1.0e-8));

    Ant::Math::Quaternion tangent;
    Ant::Math::Quaternion::CalcTangents(
        Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitZ(), -20.0),
        a,
        b,
        0.0,
        tangent);
    CHECK(tangent.Length() == Catch::Approx(1.0).margin(1.0e-8));

    const Ant::Math::Quaternion squad = Ant::Math::Quaternion::Squad(a, tangent, b, b, 0.5);
    const Ant::Math::Vector3 rotated = squad.RotateVector(Ant::Math::Vector3::UnitX());
    CHECK(rotated.Length() == Catch::Approx(1.0).margin(1.0e-8));

    const Ant::Math::Quaternion fullPath = Ant::Math::Quaternion::SquadFullPath(a, tangent, b, b, 0.5);
    CHECK(fullPath.Length() == Catch::Approx(1.0).margin(1.0e-8));
}

TEST_CASE("Quaternion deep parity decomposes swing and twist", "[Math][Quat][DeepParity]")
{
    const Ant::Math::Quaternion swing = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitY(), 30.0);
    const Ant::Math::Quaternion twist = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::UnitZ(), 45.0);
    const Ant::Math::Quaternion combined = swing * twist;

    Ant::Math::Quaternion outSwing;
    Ant::Math::Quaternion outTwist;
    combined.ToSwingTwist(Ant::Math::Vector3::UnitZ(), outSwing, outTwist);

    CHECK((outSwing * outTwist).IsNearlyEqual(combined, 1.0e-8));
    CHECK(outTwist.RotateVector(Ant::Math::Vector3::UnitZ()).IsNearlyEqual(Ant::Math::Vector3::UnitZ(), 1.0e-8));
    CHECK(combined.GetTwistAngle(Ant::Math::Vector3::UnitZ()) == Catch::Approx(Ant::Math::ToRadians(45.0)).margin(1.0e-8));
}
