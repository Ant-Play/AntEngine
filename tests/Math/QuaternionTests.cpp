#include "Math/Matrix.h"
#include "Math/Quaternion.h"
#include "Math/Rotator.h"

#include <catch_amalgamated.hpp>

#include <cmath>

namespace
{
    void CheckVector3(const Ant::Math::Vector3& value, Ant::Math::WorldReal x, Ant::Math::WorldReal y, Ant::Math::WorldReal z)
    {
        CHECK(value.X() == Catch::Approx(x).margin(0.00001f));
        CHECK(value.Y() == Catch::Approx(y).margin(0.00001f));
        CHECK(value.Z() == Catch::Approx(z).margin(0.00001f));
    }

    void CheckQuaternion(const Ant::Math::Quaternion& value, float x, float y, float z, float w)
    {
        CHECK(value.X() == Catch::Approx(x).margin(0.00001f));
        CHECK(value.Y() == Catch::Approx(y).margin(0.00001f));
        CHECK(value.Z() == Catch::Approx(z).margin(0.00001f));
        CHECK(value.W() == Catch::Approx(w).margin(0.00001f));
    }

    void CheckRotator(const Ant::Math::Rotator& value, float pitch, float yaw, float roll)
    {
        CHECK(value.Pitch() == Catch::Approx(pitch).margin(0.0001f));
        CHECK(value.Yaw() == Catch::Approx(yaw).margin(0.0001f));
        CHECK(value.Roll() == Catch::Approx(roll).margin(0.0001f));
    }
}

TEST_CASE("Rotator stores degree angles and nearly-equal checks", "[Math][Rotator]")
{
    const Ant::Math::Rotator zero = Ant::Math::Rotator::Zero();
    const Ant::Math::Rotator angles(10.0f, 20.0f, 30.0f);

    CheckRotator(zero, 0.0f, 0.0f, 0.0f);
    CHECK(zero.IsNearlyZero());
    CHECK(Ant::Math::Rotator(0.000000001, -0.000000002, 0.000000003).IsNearlyZero());
    CheckRotator(angles, 10.0f, 20.0f, 30.0f);
    CHECK(angles.IsNearlyEqual(Ant::Math::Rotator(10.000000001, 19.999999999, 30.000000001)));
    CHECK_FALSE(angles.IsNearlyEqual(Ant::Math::Rotator(10.0f, 25.0f, 30.0f)));
}

TEST_CASE("Quaternion default and identity are unit identity rotations", "[Math][Quaternion]")
{
    const Ant::Math::Quaternion defaultRotation;
    const Ant::Math::Quaternion identity = Ant::Math::Quaternion::Identity();

    CheckQuaternion(defaultRotation, 0.0f, 0.0f, 0.0f, 1.0f);
    CheckQuaternion(identity, 0.0f, 0.0f, 0.0f, 1.0f);
    CHECK(defaultRotation.IsNearlyEqual(identity));
    CheckVector3(identity.RotateVector(Ant::Math::Vector3(1.0f, 2.0f, 3.0f)), 1.0f, 2.0f, 3.0f);
}

TEST_CASE("Quaternion axis-angle rotates vectors and zero axis returns identity", "[Math][Quaternion]")
{
    const Ant::Math::Quaternion yaw = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 5.0f), 90.0f);
    const Ant::Math::Quaternion zeroAxis = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3::Zero(), 90.0f);

    CheckVector3(yaw.RotateVector(Ant::Math::Vector3(1.0f, 0.0f, 0.0f)), 0.0f, 1.0f, 0.0f);
    CHECK(zeroAxis.IsNearlyEqual(Ant::Math::Quaternion::Identity()));
}

TEST_CASE("Quaternion normalizes conjugates and inverts", "[Math][Quaternion]")
{
    const Ant::Math::Quaternion value(0.0f, 0.0f, 2.0f, 2.0f);
    const Ant::Math::Quaternion normalized = value.Normalized();
    const Ant::Math::Quaternion inverse = value.Inversed();

    CHECK(value.LengthSquared() == Catch::Approx(8.0f));
    CHECK(value.Length() == Catch::Approx(std::sqrt(8.0f)));
    CHECK(normalized.Length() == Catch::Approx(1.0f));
    CheckQuaternion(value.Conjugated(), -0.0f, -0.0f, -2.0f, 2.0f);
    CHECK((value * inverse).IsNearlyEqual(Ant::Math::Quaternion::Identity()));
    CHECK(value.Dot(value) == Catch::Approx(value.LengthSquared()));
}

TEST_CASE("Quaternion multiplication composes row-vector rotations", "[Math][Quaternion]")
{
    const Ant::Math::Quaternion yaw = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 90.0f);
    const Ant::Math::Quaternion pitch = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 1.0f, 0.0f), 90.0f);
    const Ant::Math::Quaternion combined = pitch * yaw;

    CheckVector3(combined.RotateVector(Ant::Math::Vector3(1.0f, 0.0f, 0.0f)), 0.0f, 0.0f, -1.0f);
}

TEST_CASE("Quaternion FromRotator matches Matrix4x4 yaw pitch roll rotation", "[Math][Quaternion]")
{
    const Ant::Math::Rotator yawRotator(0.0f, 90.0f, 0.0f);
    const Ant::Math::Rotator pitchRotator(90.0f, 0.0f, 0.0f);
    const Ant::Math::Rotator rollRotator(0.0f, 0.0f, 90.0f);
    const Ant::Math::Rotator mixedRotator(90.0f, 90.0f, 0.0f);

    CheckVector3(Ant::Math::Quaternion::FromRotator(yawRotator).RotateVector(Ant::Math::Vector3(1.0f, 0.0f, 0.0f)), 0.0f, 1.0f, 0.0f);
    CheckVector3(Ant::Math::Quaternion::FromRotator(pitchRotator).RotateVector(Ant::Math::Vector3(0.0f, 0.0f, 1.0f)), 1.0f, 0.0f, 0.0f);
    CheckVector3(Ant::Math::Quaternion::FromRotator(rollRotator).RotateVector(Ant::Math::Vector3(0.0f, 1.0f, 0.0f)), 0.0f, 0.0f, 1.0f);

    const Ant::Math::Vector3 source(1.0f, 0.0f, 0.0f);
    const Ant::Math::Vector3 quaternionResult = Ant::Math::Quaternion::FromRotator(mixedRotator).RotateVector(source);
    const Ant::Math::Vector3 matrixResult = Ant::Math::Matrix4x4::RotationYawPitchRollDegrees(
        mixedRotator.Yaw(),
        mixedRotator.Pitch(),
        mixedRotator.Roll()).TransformVector(source);
    CHECK(quaternionResult.IsNearlyEqual(matrixResult));
}

TEST_CASE("Quaternion converts common non-singular rotations back to rotators", "[Math][Quaternion]")
{
    CheckRotator(Ant::Math::Quaternion::FromRotator(Ant::Math::Rotator(0.0f, 45.0f, 0.0f)).ToRotator(), 0.0f, 45.0f, 0.0f);
    CheckRotator(Ant::Math::Quaternion::FromRotator(Ant::Math::Rotator(30.0f, 0.0f, 0.0f)).ToRotator(), 30.0f, 0.0f, 0.0f);
    CheckRotator(Ant::Math::Quaternion::FromRotator(Ant::Math::Rotator(0.0f, 0.0f, 20.0f)).ToRotator(), 0.0f, 0.0f, 20.0f);
}

TEST_CASE("Quaternion ToRotator preserves singular rotations", "[Math][Quaternion]")
{
    const Ant::Math::Quaternion original = Ant::Math::Quaternion::FromRotator(Ant::Math::Rotator(90.0f, 45.0f, 0.0f));
    const Ant::Math::Quaternion roundTrip = Ant::Math::Quaternion::FromRotator(original.ToRotator());
    const Ant::Math::Vector3 sample(0.0f, 1.0f, 0.0f);
    const Ant::Math::Vector3 expected = original.RotateVector(sample);

    CHECK(roundTrip.IsNearlyEqual(original));
    CheckVector3(roundTrip.RotateVector(sample), expected.X(), expected.Y(), expected.Z());
}

TEST_CASE("Quaternion ToRotator preserves near-singular rotations", "[Math][Quaternion]")
{
    const Ant::Math::Quaternion original = Ant::Math::Quaternion::FromRotator(Ant::Math::Rotator(89.5f, 45.0f, 30.0f));
    const Ant::Math::Quaternion roundTrip = Ant::Math::Quaternion::FromRotator(original.ToRotator());

    CHECK(roundTrip.IsNearlyEqual(original, 0.0002f));
}

TEST_CASE("Quaternion slerp uses shortest path and produces normalized results", "[Math][Quaternion]")
{
    const Ant::Math::Quaternion identity = Ant::Math::Quaternion::Identity();
    const Ant::Math::Quaternion yaw90 = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 90.0f);
    const Ant::Math::Quaternion negativeYaw90(-yaw90.X(), -yaw90.Y(), -yaw90.Z(), -yaw90.W());
    const Ant::Math::Quaternion halfway = Ant::Math::Quaternion::Slerp(identity, yaw90, 0.5f);
    const Ant::Math::Quaternion shortestHalfway = Ant::Math::Quaternion::Slerp(identity, negativeYaw90, 0.5f);

    CheckVector3(halfway.RotateVector(Ant::Math::Vector3(1.0f, 0.0f, 0.0f)), std::sqrt(0.5f), std::sqrt(0.5f), 0.0f);
    CHECK(shortestHalfway.IsNearlyEqual(halfway));
    CHECK(halfway.Length() == Catch::Approx(1.0f));
    CHECK(yaw90.IsNearlyEqual(negativeYaw90));
}
