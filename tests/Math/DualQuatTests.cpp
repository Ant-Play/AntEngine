#include <Ant/Math/DualQuat.h>

#include <catch_amalgamated.hpp>

namespace
{
    void CheckVector3(const Ant::Math::Vector3& value, float x, float y, float z, float tolerance = 0.00001f)
    {
        CHECK(value.X() == Catch::Approx(x).margin(tolerance));
        CHECK(value.Y() == Catch::Approx(y).margin(tolerance));
        CHECK(value.Z() == Catch::Approx(z).margin(tolerance));
    }
}

TEST_CASE("DualQuaternion identity leaves points unchanged", "[Math][DualQuat]")
{
    const Ant::Math::DualQuaternion identity = Ant::Math::DualQuaternion::Identity();

    CHECK(identity.Real().IsNearlyEqual(Ant::Math::Quaternion::Identity()));
    CheckVector3(identity.Translation(), 0.0f, 0.0f, 0.0f);
    CheckVector3(identity.TransformPoint(Ant::Math::Vector3(1.0f, 2.0f, 3.0f)), 1.0f, 2.0f, 3.0f);
}

TEST_CASE("DualQuaternion transforms points with rotation and translation", "[Math][DualQuat]")
{
    const Ant::Math::Quaternion yaw90 =
        Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), 90.0f);
    const Ant::Math::DualQuaternion dualQuat =
        Ant::Math::DualQuaternion::FromRotationTranslation(yaw90, Ant::Math::Vector3(10.0f, 20.0f, 30.0f));

    CheckVector3(dualQuat.TransformPoint(Ant::Math::Vector3(1.0f, 0.0f, 2.0f)), 10.0f, 21.0f, 32.0f);
}

TEST_CASE("DualQuaternion extracts translation from dual part", "[Math][DualQuat]")
{
    const Ant::Math::Quaternion pitch90 =
        Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0f, 1.0f, 0.0f), 90.0f);
    const Ant::Math::DualQuaternion dualQuat =
        Ant::Math::DualQuaternion::FromRotationTranslation(pitch90, Ant::Math::Vector3(-3.0f, 4.0f, 5.0f));

    CheckVector3(dualQuat.Translation(), -3.0f, 4.0f, 5.0f);
}

TEST_CASE("DualQuaternion FromTransform preserves rigid transform behavior", "[Math][DualQuat]")
{
    const Ant::Math::Quaternion roll90 =
        Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(1.0f, 0.0f, 0.0f), 90.0f);
    const Ant::Math::Transform transform(
        Ant::Math::Vector3(3.0f, 4.0f, 5.0f),
        roll90,
        Ant::Math::Vector3(1.0f, 1.0f, 1.0f));
    const Ant::Math::DualQuaternion dualQuat = Ant::Math::DualQuaternion::FromTransform(transform);
    const Ant::Math::Vector3 point(0.0f, 2.0f, 0.0f);

    CHECK(dualQuat.Real().IsNearlyEqual(roll90));
    CheckVector3(dualQuat.Translation(), 3.0f, 4.0f, 5.0f);
    CHECK(dualQuat.TransformPoint(point).IsNearlyEqual(transform.TransformPoint(point)));
}

TEST_CASE("DualQuaternion FromTransform ignores non-rigid scale", "[Math][DualQuat]")
{
    const Ant::Math::Transform transform(
        Ant::Math::Vector3(3.0f, 4.0f, 5.0f),
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Vector3(2.0f, 2.0f, 2.0f));
    const Ant::Math::DualQuaternion dualQuat = Ant::Math::DualQuaternion::FromTransform(transform);
    const Ant::Math::Vector3 point(1.0f, 2.0f, 3.0f);

    CheckVector3(dualQuat.TransformPoint(point), 4.0f, 6.0f, 8.0f);
    CHECK_FALSE(dualQuat.TransformPoint(point).IsNearlyEqual(transform.TransformPoint(point)));
}

TEST_CASE("DualQuaternion normalized lerp interpolates midpoint translation", "[Math][DualQuat]")
{
    const Ant::Math::DualQuaternion start = Ant::Math::DualQuaternion::Identity();
    const Ant::Math::DualQuaternion end = Ant::Math::DualQuaternion::FromRotationTranslation(
        Ant::Math::Quaternion::Identity(),
        Ant::Math::Vector3(10.0f, 20.0f, 30.0f));
    const Ant::Math::DualQuaternion midpoint = Ant::Math::DualQuaternion::LerpNormalized(start, end, 0.5f);

    CHECK(midpoint.Real().Length() == Catch::Approx(1.0f));
    CheckVector3(midpoint.Translation(), 5.0f, 10.0f, 15.0f);
}
