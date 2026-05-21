#include "Math/TransformCalculus.h"

#include <catch_amalgamated.hpp>

#include <type_traits>

namespace
{
    template <typename VectorType, typename T>
    void CheckVector3(const VectorType& value, T x, T y, T z, T tolerance = Ant::Math::RealTraits<T>::KindaSmallNumber * T{ 10 })
    {
        CHECK(value.X() == Catch::Approx(x).margin(static_cast<double>(tolerance)));
        CHECK(value.Y() == Catch::Approx(y).margin(static_cast<double>(tolerance)));
        CHECK(value.Z() == Catch::Approx(z).margin(static_cast<double>(tolerance)));
    }
}

TEST_CASE("Transform calculus aliases default to double and expose explicit float aliases", "[Math][TransformCalculus]")
{
    STATIC_REQUIRE(std::is_same_v<Ant::Math::TranslationTransform3, Ant::Math::TTranslationTransform3<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::ScaleTransform3, Ant::Math::TScaleTransform3<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RotationTransform3, Ant::Math::TRotationTransform3<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RigidTransform3, Ant::Math::TRigidTransform3<double>>);

    STATIC_REQUIRE(std::is_same_v<Ant::Math::TranslationTransform3f::RealType, float>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::ScaleTransform3f::RealType, float>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RotationTransform3f::RealType, float>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RigidTransform3f::RealType, float>);

    STATIC_REQUIRE(std::is_same_v<Ant::Math::TranslationTransform3d::RealType, double>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::ScaleTransform3d::RealType, double>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RotationTransform3d::RealType, double>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RigidTransform3d::RealType, double>);
}

TEST_CASE("TranslationTransform3 offsets points but not vectors", "[Math][TransformCalculus]")
{
    const Ant::Math::TranslationTransform3 translation(Ant::Math::Vector3(10.0, -2.0, 5.0));

    STATIC_REQUIRE(std::is_same_v<decltype(translation.Offset()), const Ant::Math::Vector3&>);
    STATIC_REQUIRE(std::is_same_v<decltype(translation.ToTransform()), Ant::Math::Transform>);

    CheckVector3(translation.Offset(), 10.0, -2.0, 5.0);
    CheckVector3(translation.TransformPoint(Ant::Math::Vector3(1.0, 2.0, 3.0)), 11.0, 0.0, 8.0);
    CheckVector3(translation.TransformVector(Ant::Math::Vector3(1.0, 2.0, 3.0)), 1.0, 2.0, 3.0);
    CheckVector3(translation.Inversed().TransformPoint(translation.TransformPoint(Ant::Math::Vector3(1.0, 2.0, 3.0))), 1.0, 2.0, 3.0);
    CHECK(translation.ToTransform().TransformPoint(Ant::Math::Vector3(1.0, 2.0, 3.0)).IsNearlyEqual(translation.TransformPoint(Ant::Math::Vector3(1.0, 2.0, 3.0))));
}

TEST_CASE("Float TranslationTransform3f preserves render-space behavior", "[Math][TransformCalculus]")
{
    const Ant::Math::TranslationTransform3f translation(Ant::Math::Vector3f(10.0f, -2.0f, 5.0f));

    STATIC_REQUIRE(std::is_same_v<decltype(translation.Offset()), const Ant::Math::Vector3f&>);
    STATIC_REQUIRE(std::is_same_v<decltype(translation.ToTransform()), Ant::Math::Transform3f>);

    CheckVector3(translation.Offset(), 10.0f, -2.0f, 5.0f);
    CheckVector3(translation.TransformPoint(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f)), 11.0f, 0.0f, 8.0f);
    CheckVector3(translation.TransformVector(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f)), 1.0f, 2.0f, 3.0f);
    CHECK(translation.ToTransform().TransformPoint(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f)).IsNearlyEqual(translation.TransformPoint(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f))));
}

TEST_CASE("ScaleTransform3 inverses with safe reciprocals", "[Math][TransformCalculus]")
{
    const Ant::Math::ScaleTransform3 scale(Ant::Math::Vector3(2.0, 0.0, -4.0));

    CheckVector3(scale.Scale(), 2.0, 0.0, -4.0);
    CheckVector3(scale.TransformPoint(Ant::Math::Vector3(3.0, 5.0, -2.0)), 6.0, 0.0, 8.0);
    CheckVector3(scale.TransformVector(Ant::Math::Vector3(3.0, 5.0, -2.0)), 6.0, 0.0, 8.0);
    CheckVector3(scale.Inversed().Scale(), 0.5, 0.0, -0.25);
    CheckVector3(scale.Inversed().TransformVector(scale.TransformVector(Ant::Math::Vector3(3.0, 5.0, -2.0))), 3.0, 0.0, -2.0);
    CHECK(scale.ToTransform().TransformVector(Ant::Math::Vector3(3.0, 5.0, -2.0)).IsNearlyEqual(scale.TransformVector(Ant::Math::Vector3(3.0, 5.0, -2.0))));
}

TEST_CASE("RotationTransform3 inverses rotate points and vectors back", "[Math][TransformCalculus]")
{
    const Ant::Math::Quaternion yaw90 = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0, 0.0, 1.0), 90.0);
    const Ant::Math::RotationTransform3 rotation(yaw90);

    CHECK(rotation.Rotation().IsNearlyEqual(yaw90));
    CheckVector3(rotation.TransformPoint(Ant::Math::Vector3(1.0, 0.0, 0.0)), 0.0, 1.0, 0.0);
    CheckVector3(rotation.TransformVector(Ant::Math::Vector3(1.0, 0.0, 0.0)), 0.0, 1.0, 0.0);
    CheckVector3(rotation.Inversed().TransformPoint(rotation.TransformPoint(Ant::Math::Vector3(3.0, 4.0, 5.0))), 3.0, 4.0, 5.0);
    CHECK(rotation.ToTransform().TransformVector(Ant::Math::Vector3(1.0, 0.0, 0.0)).IsNearlyEqual(rotation.TransformVector(Ant::Math::Vector3(1.0, 0.0, 0.0))));
}

TEST_CASE("RigidTransform3 round-trips through Transform while ignoring scale on import", "[Math][TransformCalculus]")
{
    const Ant::Math::Quaternion yaw90 = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0, 0.0, 1.0), 90.0);
    const Ant::Math::RigidTransform3 rigid(Ant::Math::Vector3(10.0, 20.0, 30.0), yaw90);
    const Ant::Math::Transform scaledSource(Ant::Math::Vector3(2.0, 4.0, 6.0), yaw90, Ant::Math::Vector3(2.0, 3.0, 4.0));

    CheckVector3(rigid.Translation(), 10.0, 20.0, 30.0);
    CHECK(rigid.Rotation().IsNearlyEqual(yaw90));
    CheckVector3(rigid.TransformPoint(Ant::Math::Vector3(1.0, 0.0, 0.0)), 10.0, 21.0, 30.0);
    CheckVector3(rigid.TransformVector(Ant::Math::Vector3(1.0, 0.0, 0.0)), 0.0, 1.0, 0.0);
    CheckVector3(rigid.Inversed().TransformPoint(rigid.TransformPoint(Ant::Math::Vector3(3.0, 4.0, 5.0))), 3.0, 4.0, 5.0);
    CHECK(rigid.ToTransform().TransformPoint(Ant::Math::Vector3(1.0, 0.0, 0.0)).IsNearlyEqual(rigid.TransformPoint(Ant::Math::Vector3(1.0, 0.0, 0.0))));

    const Ant::Math::RigidTransform3 fromTransform = Ant::Math::RigidTransform3::FromTransform(scaledSource);
    CheckVector3(fromTransform.TransformVector(Ant::Math::Vector3(1.0, 0.0, 0.0)), 0.0, 1.0, 0.0);
    CheckVector3(fromTransform.TransformPoint(Ant::Math::Vector3(1.0, 0.0, 0.0)), 2.0, 5.0, 6.0);
}

TEST_CASE("Transform calculus composition applies child then parent", "[Math][TransformCalculus]")
{
    const Ant::Math::Quaternion yaw90 = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0, 0.0, 1.0), 90.0);
    const Ant::Math::Quaternion pitch90 = Ant::Math::Quaternion::FromAxisAngleDegrees(Ant::Math::Vector3(0.0, 1.0, 0.0), 90.0);
    const Ant::Math::TranslationTransform3 translation(Ant::Math::Vector3(10.0, 0.0, 0.0));
    const Ant::Math::RotationTransform3 rotation(yaw90);
    const Ant::Math::RigidTransform3 parent(Ant::Math::Vector3(10.0, 0.0, 0.0), yaw90);
    const Ant::Math::RigidTransform3 child(Ant::Math::Vector3(0.0, 2.0, 0.0), pitch90);
    const Ant::Math::Vector3 point(1.0, 0.0, 0.0);

    const Ant::Math::RigidTransform3 translateAfterRotate = Ant::Math::Compose(translation, rotation);
    CheckVector3(translateAfterRotate.TransformPoint(point), 10.0, 1.0, 0.0);

    const Ant::Math::RigidTransform3 combined = Ant::Math::Compose(parent, child);
    CHECK(combined.TransformPoint(point).IsNearlyEqual(parent.TransformPoint(child.TransformPoint(point))));
    CheckVector3(combined.TransformPoint(point), 8.0, 0.0, -1.0);
}
