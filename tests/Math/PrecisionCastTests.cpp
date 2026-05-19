#include <Ant/Math/PrecisionCast.h>

#include <catch_amalgamated.hpp>

#include <limits>

TEST_CASE("PrecisionCast widens float vectors explicitly", "[Math][PrecisionCast]")
{
    const Ant::Math::Vector3f value(1.25f, -2.5f, 3.75f);
    const Ant::Math::Vector3d widened = Ant::Math::ToVector3d(value);

    CHECK(widened.X() == Catch::Approx(1.25));
    CHECK(widened.Y() == Catch::Approx(-2.5));
    CHECK(widened.Z() == Catch::Approx(3.75));
}

TEST_CASE("PrecisionCast narrows double vectors explicitly", "[Math][PrecisionCast]")
{
    const Ant::Math::Vector4d value(1.25, -2.5, 3.75, -4.5);
    const Ant::Math::Vector4f narrowed = Ant::Math::ToVector4f(value);

    CHECK(narrowed.X() == Catch::Approx(1.25f));
    CHECK(narrowed.Y() == Catch::Approx(-2.5f));
    CHECK(narrowed.Z() == Catch::Approx(3.75f));
    CHECK(narrowed.W() == Catch::Approx(-4.5f));
}

TEST_CASE("PrecisionCast widens float matrices explicitly", "[Math][PrecisionCast]")
{
    const Ant::Math::Matrix4x4f matrix(
        1.0f, 2.0f, 3.0f, 4.0f,
        5.0f, 6.0f, 7.0f, 8.0f,
        9.0f, 10.0f, 11.0f, 12.0f,
        13.0f, 14.0f, 15.0f, 16.0f);
    const Ant::Math::Matrix4x4d widened = Ant::Math::ToMatrix4x4d(matrix);

    CHECK(widened.At(0, 0) == Catch::Approx(1.0));
    CHECK(widened.At(2, 3) == Catch::Approx(12.0));
    CHECK(widened.At(3, 2) == Catch::Approx(15.0));
}

TEST_CASE("PrecisionCast narrows double matrices explicitly", "[Math][PrecisionCast]")
{
    const Ant::Math::Matrix4x4d matrix(
        1.0, 2.0, 3.0, 4.0,
        5.0, 6.0, 7.0, 8.0,
        9.0, 10.0, 11.0, 12.0,
        13.0, 14.0, 15.0, 16.0);
    const Ant::Math::Matrix4x4f narrowed = Ant::Math::ToMatrix4x4f(matrix);

    CHECK(narrowed.At(0, 0) == Catch::Approx(1.0f));
    CHECK(narrowed.At(2, 3) == Catch::Approx(12.0f));
    CHECK(narrowed.At(3, 2) == Catch::Approx(15.0f));
}

TEST_CASE("PrecisionCast narrows scalar reals with checked and clamped helpers", "[Math][PrecisionCast]")
{
    float narrowed = 0.0f;

    CHECK(Ant::Math::TryRealToFloat(42.5, narrowed));
    CHECK(narrowed == Catch::Approx(42.5f));
    CHECK(Ant::Math::RealToFloatChecked(-12.25) == Catch::Approx(-12.25f));
    CHECK(Ant::Math::RealToFloatClamped(static_cast<double>(std::numeric_limits<float>::max()) * 2.0)
        == std::numeric_limits<float>::max());
    CHECK(Ant::Math::RealToFloatClamped(-static_cast<double>(std::numeric_limits<float>::max()) * 2.0)
        == -std::numeric_limits<float>::max());
    CHECK_FALSE(Ant::Math::TryRealToFloat(std::numeric_limits<double>::quiet_NaN(), narrowed));
    CHECK_FALSE(Ant::Math::TryRealToFloat(std::numeric_limits<double>::infinity(), narrowed));
    CHECK_FALSE(Ant::Math::TryRealToFloat(static_cast<double>(std::numeric_limits<float>::max()) * 2.0, narrowed));
}

TEST_CASE("PrecisionCast covers matrix3 quaternion rotator and transform families", "[Math][PrecisionCast]")
{
    const Ant::Math::Matrix3x3d matrix3(
        1.0, 2.0, 3.0,
        4.0, 5.0, 6.0,
        7.0, 8.0, 9.0);
    const Ant::Math::Quaterniond quat = Ant::Math::Quaterniond::FromAxisAngleDegrees(Ant::Math::Vector3d(0.0, 0.0, 1.0), 90.0);
    const Ant::Math::Rotatord rotator(10.0, 20.0, 30.0);
    const Ant::Math::Transform3d transform(Ant::Math::Vector3d(1.0, 2.0, 3.0), quat, Ant::Math::Vector3d(2.0, 2.0, 2.0));

    const Ant::Math::Matrix3x3f matrix3f = Ant::Math::ToMatrix3x3f(matrix3);
    const Ant::Math::Quaternionf quatf = Ant::Math::ToQuaternionf(quat);
    const Ant::Math::Rotatorf rotatorf = Ant::Math::ToRotatorf(rotator);
    const Ant::Math::Transform3f transformf = Ant::Math::ToTransform3f(transform);

    CHECK(matrix3f.At(2, 1) == Catch::Approx(8.0f));
    CHECK(quatf.Length() == Catch::Approx(1.0f));
    CHECK(rotatorf.Roll() == Catch::Approx(30.0f));
    CHECK(transformf.GetPosition().Z() == Catch::Approx(3.0f));
    CHECK(Ant::Math::ToTransform3d(transformf).GetScale().X() == Catch::Approx(2.0));
}

TEST_CASE("PrecisionCast covers geometry and bounds families", "[Math][PrecisionCast]")
{
    const Ant::Math::Rayd ray(Ant::Math::Vector3d(1.0, 2.0, 3.0), Ant::Math::Vector3d(0.0, 0.0, 2.0));
    const Ant::Math::Planed plane(Ant::Math::Vector3d(0.0, 2.0, 0.0), -4.0);
    const Ant::Math::Sphered sphere(Ant::Math::Vector3d(1.0, 2.0, 3.0), 4.0);
    const Ant::Math::Boxd box(Ant::Math::Vector3d(-1.0, -2.0, -3.0), Ant::Math::Vector3d(4.0, 5.0, 6.0));
    const Ant::Math::Box2Dd box2(Ant::Math::Vector2d(-1.0, -2.0), Ant::Math::Vector2d(3.0, 4.0));
    const Ant::Math::BoxSphereBounds3d bounds(Ant::Math::Vector3d(10.0, 20.0, 30.0), Ant::Math::Vector3d(1.0, 2.0, 3.0), 4.0);
    const Ant::Math::CompactBoxSphereBounds3d compact(Ant::Math::Vector3d(10.0, 20.0, 30.0), Ant::Math::Vector3f(1.0f, 2.0f, 3.0f), 4.0f);

    CHECK(Ant::Math::ToRayf(ray).Direction().Z() == Catch::Approx(1.0f));
    CHECK(Ant::Math::ToPlanef(plane).Distance() == Catch::Approx(-2.0f));
    CHECK(Ant::Math::ToSpheref(sphere).Radius() == Catch::Approx(4.0f));
    CHECK(Ant::Math::ToBoxf(box).Max().Y() == Catch::Approx(5.0f));
    CHECK(Ant::Math::ToBox2Df(box2).Max().X() == Catch::Approx(3.0f));
    CHECK(Ant::Math::ToBoxSphereBounds3f(bounds).BoxExtent().Z() == Catch::Approx(3.0f));
    CHECK(Ant::Math::ToBoxSphereBounds3d(compact).Origin().X() == Catch::Approx(10.0));
}
