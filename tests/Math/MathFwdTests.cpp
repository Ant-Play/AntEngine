#include <Ant/Math/MathFwd.h>

#include <catch_amalgamated.hpp>

#include <type_traits>

TEST_CASE("MathFwd exposes canonical float aliases", "[Math][MathFwd]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector2f, Ant::Math::Vector2>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector3f, Ant::Math::Vector3>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector4f, Ant::Math::Vector4>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Matrix4x4f, Ant::Math::Matrix4x4>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Quaternionf, Ant::Math::Quaternion>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Rotatorf, Ant::Math::Rotator>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Transform3f, Ant::Math::Transform>);
}

TEST_CASE("MathFwd exposes canonical double aliases for existing double types", "[Math][MathFwd]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector2d, Ant::Math::TVector2<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector3d, Ant::Math::TVector3<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector4d, Ant::Math::TVector4<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Matrix3x3d, Ant::Math::TMatrix3x3<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Matrix4x4d, Ant::Math::TMatrix4x4<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Quaterniond, Ant::Math::TQuat<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Rotatord, Ant::Math::TRotator<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Transform3d, Ant::Math::TTransform<double>>);

    const Ant::Math::Vector3f floatValue(1.0f, 2.0f, 3.0f);
    const Ant::Math::Vector3d doubleValue(1.0, 2.0, 3.0);

    CHECK(floatValue.Z() == Catch::Approx(3.0f));
    CHECK(doubleValue.Z() == Catch::Approx(3.0));
}
