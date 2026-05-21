#include "Math/MathFwd.h"

#include <catch_amalgamated.hpp>

#include <type_traits>

TEST_CASE("MathFwd exposes double world defaults and explicit float aliases", "[Math][MathFwd]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector2, Ant::Math::Vector2d>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector3, Ant::Math::Vector3d>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector4, Ant::Math::Vector4d>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Matrix4x4, Ant::Math::Matrix4x4d>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Quaternion, Ant::Math::Quaterniond>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Rotator, Ant::Math::Rotatord>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Transform, Ant::Math::Transform3d>);

    STATIC_CHECK(std::is_same_v<Ant::Math::Vector2f, Ant::Math::TVector2<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector3f, Ant::Math::TVector3<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector4f, Ant::Math::TVector4<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Matrix4x4f, Ant::Math::TMatrix4x4<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Quaternionf, Ant::Math::TQuat<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Rotatorf, Ant::Math::TRotator<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Transform3f, Ant::Math::TTransform<float>>);
}

TEST_CASE("MathFwd includes Ant-owned public math types", "[Math][MathFwd]")
{
    const Ant::Math::Vector3f floatValue(1.0f, 2.0f, 3.0f);
    const Ant::Math::Vector3 doubleValue(1.0, 2.0, 3.0);
    const Ant::Math::IntPoint point(1, 2);

    CHECK(floatValue.Z() == Catch::Approx(3.0f));
    CHECK(doubleValue.Z() == Catch::Approx(3.0));
    CHECK(point.Y() == 2);
}
