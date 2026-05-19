#include <Ant/Math/TransformCalculus.h>

#include <catch_amalgamated.hpp>

namespace
{
    void CheckVector3(const Ant::Math::Vector3f& value, float x, float y, float z, float tolerance = 0.00001f)
    {
        CHECK(value.X() == Catch::Approx(x).margin(tolerance));
        CHECK(value.Y() == Catch::Approx(y).margin(tolerance));
        CHECK(value.Z() == Catch::Approx(z).margin(tolerance));
    }
}

TEST_CASE("TranslationTransform3 offsets points but not vectors", "[Math][TransformCalculus]")
{
    const Ant::Math::TranslationTransform3 translation(Ant::Math::Vector3f(10.0f, -2.0f, 5.0f));

    CheckVector3(translation.Offset(), 10.0f, -2.0f, 5.0f);
    CheckVector3(translation.TransformPoint(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f)), 11.0f, 0.0f, 8.0f);
    CheckVector3(translation.TransformVector(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f)), 1.0f, 2.0f, 3.0f);
    CheckVector3(translation.Inversed().TransformPoint(translation.TransformPoint(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f))), 1.0f, 2.0f, 3.0f);
    CHECK(translation.ToTransform().TransformPoint(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f)).IsNearlyEqual(translation.TransformPoint(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f))));
}

TEST_CASE("ScaleTransform3 inverses with safe reciprocals", "[Math][TransformCalculus]")
{
    const Ant::Math::ScaleTransform3 scale(Ant::Math::Vector3f(2.0f, 0.0f, -4.0f));

    CheckVector3(scale.Scale(), 2.0f, 0.0f, -4.0f);
    CheckVector3(scale.TransformPoint(Ant::Math::Vector3f(3.0f, 5.0f, -2.0f)), 6.0f, 0.0f, 8.0f);
    CheckVector3(scale.TransformVector(Ant::Math::Vector3f(3.0f, 5.0f, -2.0f)), 6.0f, 0.0f, 8.0f);
    CheckVector3(scale.Inversed().Scale(), 0.5f, 0.0f, -0.25f);
    CheckVector3(scale.Inversed().TransformVector(scale.TransformVector(Ant::Math::Vector3f(3.0f, 5.0f, -2.0f))), 3.0f, 0.0f, -2.0f);
    CHECK(scale.ToTransform().TransformVector(Ant::Math::Vector3f(3.0f, 5.0f, -2.0f)).IsNearlyEqual(scale.TransformVector(Ant::Math::Vector3f(3.0f, 5.0f, -2.0f))));
}

TEST_CASE("RotationTransform3 inverses rotate points and vectors back", "[Math][TransformCalculus]")
{
    const Ant::Math::Quaternionf yaw90 = Ant::Math::Quaternionf::FromAxisAngleDegrees(Ant::Math::Vector3f(0.0f, 0.0f, 1.0f), 90.0f);
    const Ant::Math::RotationTransform3 rotation(yaw90);

    CHECK(rotation.Rotation().IsNearlyEqual(yaw90));
    CheckVector3(rotation.TransformPoint(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)), 0.0f, 1.0f, 0.0f);
    CheckVector3(rotation.TransformVector(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)), 0.0f, 1.0f, 0.0f);
    CheckVector3(rotation.Inversed().TransformPoint(rotation.TransformPoint(Ant::Math::Vector3f(3.0f, 4.0f, 5.0f))), 3.0f, 4.0f, 5.0f);
    CHECK(rotation.ToTransform().TransformVector(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)).IsNearlyEqual(rotation.TransformVector(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f))));
}

TEST_CASE("RigidTransform3 round-trips through Transform while ignoring scale on import", "[Math][TransformCalculus]")
{
    const Ant::Math::Quaternionf yaw90 = Ant::Math::Quaternionf::FromAxisAngleDegrees(Ant::Math::Vector3f(0.0f, 0.0f, 1.0f), 90.0f);
    const Ant::Math::RigidTransform3 rigid(Ant::Math::Vector3f(10.0f, 20.0f, 30.0f), yaw90);
    const Ant::Math::Transform3f scaledSource(Ant::Math::Vector3f(2.0f, 4.0f, 6.0f), yaw90, Ant::Math::Vector3f(2.0f, 3.0f, 4.0f));

    CheckVector3(rigid.Translation(), 10.0f, 20.0f, 30.0f);
    CHECK(rigid.Rotation().IsNearlyEqual(yaw90));
    CheckVector3(rigid.TransformPoint(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)), 10.0f, 21.0f, 30.0f);
    CheckVector3(rigid.TransformVector(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)), 0.0f, 1.0f, 0.0f);
    CheckVector3(rigid.Inversed().TransformPoint(rigid.TransformPoint(Ant::Math::Vector3f(3.0f, 4.0f, 5.0f))), 3.0f, 4.0f, 5.0f);
    CHECK(rigid.ToTransform().TransformPoint(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)).IsNearlyEqual(rigid.TransformPoint(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f))));

    const Ant::Math::RigidTransform3 fromTransform = Ant::Math::RigidTransform3::FromTransform(scaledSource);
    CheckVector3(fromTransform.TransformVector(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)), 0.0f, 1.0f, 0.0f);
    CheckVector3(fromTransform.TransformPoint(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)), 2.0f, 5.0f, 6.0f);
}

TEST_CASE("Transform calculus composition applies child then parent", "[Math][TransformCalculus]")
{
    const Ant::Math::Quaternionf yaw90 = Ant::Math::Quaternionf::FromAxisAngleDegrees(Ant::Math::Vector3f(0.0f, 0.0f, 1.0f), 90.0f);
    const Ant::Math::Quaternionf pitch90 = Ant::Math::Quaternionf::FromAxisAngleDegrees(Ant::Math::Vector3f(0.0f, 1.0f, 0.0f), 90.0f);
    const Ant::Math::TranslationTransform3 translation(Ant::Math::Vector3f(10.0f, 0.0f, 0.0f));
    const Ant::Math::RotationTransform3 rotation(yaw90);
    const Ant::Math::RigidTransform3 parent(Ant::Math::Vector3f(10.0f, 0.0f, 0.0f), yaw90);
    const Ant::Math::RigidTransform3 child(Ant::Math::Vector3f(0.0f, 2.0f, 0.0f), pitch90);
    const Ant::Math::Vector3f point(1.0f, 0.0f, 0.0f);

    const Ant::Math::RigidTransform3 translateAfterRotate = Ant::Math::Compose(translation, rotation);
    CheckVector3(translateAfterRotate.TransformPoint(point), 10.0f, 1.0f, 0.0f);

    const Ant::Math::RigidTransform3 combined = Ant::Math::Compose(parent, child);
    CHECK(combined.TransformPoint(point).IsNearlyEqual(parent.TransformPoint(child.TransformPoint(point))));
    CheckVector3(combined.TransformPoint(point), 8.0f, 0.0f, -1.0f);
}
