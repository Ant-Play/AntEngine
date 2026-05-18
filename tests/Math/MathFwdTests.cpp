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
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector2d, Ant::Math::DoubleVector2>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector3d, Ant::Math::DoubleVector3>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector4d, Ant::Math::DoubleVector4>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Matrix4x4d, Ant::Math::DoubleMatrix4x4>);

    const Ant::Math::Vector3f floatValue(1.0f, 2.0f, 3.0f);
    const Ant::Math::Vector3d doubleValue(1.0, 2.0, 3.0);

    CHECK(floatValue.Z() == Catch::Approx(3.0f));
    CHECK(doubleValue.Z() == Catch::Approx(3.0));
}
