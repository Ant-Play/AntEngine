#include "Math/MathFwd.h"

#include <catch_amalgamated.hpp>

#include <cstdint>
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

TEST_CASE("MathFwd exposes UE-style aliases for world and render precision", "[Math][MathFwd]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::FVector, Ant::Math::Vector3>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FVector2D, Ant::Math::Vector2>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FVector4, Ant::Math::Vector4>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FQuat, Ant::Math::Quaternion>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FMatrix, Ant::Math::Matrix4x4>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FPlane, Ant::Math::Plane>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FTransform, Ant::Math::Transform>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FSphere, Ant::Math::Sphere>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FBox, Ant::Math::Box>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FRotator, Ant::Math::Rotator>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FRay, Ant::Math::Ray>);

    STATIC_CHECK(std::is_same_v<Ant::Math::FVector3f, Ant::Math::Vector3f>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FVector3d, Ant::Math::Vector3d>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FMatrix44f, Ant::Math::Matrix4x4f>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FMatrix44d, Ant::Math::Matrix4x4d>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FTransform3f, Ant::Math::Transform3f>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FTransform3d, Ant::Math::Transform3d>);

    const Ant::Math::Vector3f floatValue(1.0f, 2.0f, 3.0f);
    const Ant::Math::FVector doubleValue(1.0, 2.0, 3.0);

    CHECK(floatValue.Z() == Catch::Approx(3.0f));
    CHECK(doubleValue.Z() == Catch::Approx(3.0));
}

TEST_CASE("MathFwd exposes UE-style int aliases for current int32 types", "[Math][MathFwd][Int]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::FIntPoint, Ant::Math::IntPoint>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FIntRect, Ant::Math::IntRect>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FIntVector, Ant::Math::IntVector3>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FIntVector2, Ant::Math::IntVector2>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FIntVector3, Ant::Math::IntVector3>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FIntVector4, Ant::Math::IntVector4>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FInt32Vector, Ant::Math::IntVector3>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FInt32Vector2, Ant::Math::IntVector2>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FInt32Vector3, Ant::Math::IntVector3>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FInt32Vector4, Ant::Math::IntVector4>);
}

TEST_CASE("MathFwd exposes UE-style 64-bit and unsigned integer aliases", "[Math][MathFwd][Int]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::FInt64Point, Ant::Math::TIntPoint<std::int64_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FUint32Point, Ant::Math::TIntPoint<std::uint32_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FUint64Point, Ant::Math::TIntPoint<std::uint64_t>>);

    STATIC_CHECK(std::is_same_v<Ant::Math::FInt64Rect, Ant::Math::TIntRect<std::int64_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FUint32Rect, Ant::Math::TIntRect<std::uint32_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FUint64Rect, Ant::Math::TIntRect<std::uint64_t>>);

    STATIC_CHECK(std::is_same_v<Ant::Math::FInt64Vector, Ant::Math::TIntVector3<std::int64_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FInt64Vector2, Ant::Math::TIntVector2<std::int64_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FInt64Vector3, Ant::Math::TIntVector3<std::int64_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FInt64Vector4, Ant::Math::TIntVector4<std::int64_t>>);

    STATIC_CHECK(std::is_same_v<Ant::Math::FUintVector, Ant::Math::TIntVector3<std::uint32_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FUintVector2, Ant::Math::TIntVector2<std::uint32_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FUintVector3, Ant::Math::TIntVector3<std::uint32_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FUintVector4, Ant::Math::TIntVector4<std::uint32_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FUint32Vector, Ant::Math::TIntVector3<std::uint32_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FUint32Vector2, Ant::Math::TIntVector2<std::uint32_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FUint32Vector3, Ant::Math::TIntVector3<std::uint32_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FUint32Vector4, Ant::Math::TIntVector4<std::uint32_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FUint64Vector, Ant::Math::TIntVector3<std::uint64_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FUint64Vector2, Ant::Math::TIntVector2<std::uint64_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FUint64Vector3, Ant::Math::TIntVector3<std::uint64_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FUint64Vector4, Ant::Math::TIntVector4<std::uint64_t>>);
}
