#include <Ant/Math/Geometry.h>
#include <Ant/Math/MathFwd.h>
#include <Ant/Math/Matrix.h>
#include <Ant/Math/PrecisionCast.h>
#include <Ant/Math/Quaternion.h>
#include <Ant/Math/Transform.h>
#include <Ant/Math/Vector.h>

#include <catch_amalgamated.hpp>

#include <type_traits>

TEST_CASE("Template math surface exposes LWC world defaults and render aliases", "[Math][Templates]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::TVector<float>, Ant::Math::TVector3<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::TMatrix<float>, Ant::Math::TMatrix4x4<float>>);

    STATIC_CHECK(std::is_same_v<Ant::Math::WorldReal, double>);
    STATIC_CHECK(std::is_same_v<Ant::Math::RenderReal, float>);

    STATIC_CHECK(std::is_same_v<Ant::Math::Vector2, Ant::Math::TVector2<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector3, Ant::Math::TVector3<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector4, Ant::Math::TVector4<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Matrix3x3, Ant::Math::TMatrix3x3<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Matrix4x4, Ant::Math::TMatrix4x4<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Quaternion, Ant::Math::TQuat<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Rotator, Ant::Math::TRotator<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Transform, Ant::Math::TTransform<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Ray, Ant::Math::TRay<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Plane, Ant::Math::TPlane<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Sphere, Ant::Math::TSphere<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Box, Ant::Math::TBox<double>>);

    STATIC_CHECK(std::is_same_v<Ant::Math::Vector3f, Ant::Math::TVector3<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Matrix4x4f, Ant::Math::TMatrix4x4<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Quaternionf, Ant::Math::TQuat<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Rotatorf, Ant::Math::TRotator<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Transform3f, Ant::Math::TTransform<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Rayf, Ant::Math::TRay<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Planef, Ant::Math::TPlane<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Spheref, Ant::Math::TSphere<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Boxf, Ant::Math::TBox<float>>);

    STATIC_CHECK(std::is_same_v<Ant::Math::Vector3d, Ant::Math::TVector3<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Matrix4x4d, Ant::Math::TMatrix4x4<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Quaterniond, Ant::Math::TQuat<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Rotatord, Ant::Math::TRotator<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Transform3d, Ant::Math::TTransform<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Rayd, Ant::Math::TRay<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Planed, Ant::Math::TPlane<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Sphered, Ant::Math::TSphere<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Boxd, Ant::Math::TBox<double>>);
}

TEST_CASE("MathFwd exposes UE-style LWC aliases", "[Math][Templates][MathFwd]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::FVector, Ant::Math::TVector3<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FVector2D, Ant::Math::TVector2<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FVector4, Ant::Math::TVector4<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FQuat, Ant::Math::TQuat<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FMatrix, Ant::Math::TMatrix4x4<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FPlane, Ant::Math::TPlane<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FTransform, Ant::Math::TTransform<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FSphere, Ant::Math::TSphere<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FBox, Ant::Math::TBox<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FRotator, Ant::Math::TRotator<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FRay, Ant::Math::TRay<double>>);

    STATIC_CHECK(std::is_same_v<Ant::Math::FVector3f, Ant::Math::TVector3<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FVector3d, Ant::Math::TVector3<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FMatrix44f, Ant::Math::TMatrix4x4<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FMatrix44d, Ant::Math::TMatrix4x4<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FTransform3f, Ant::Math::TTransform<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FTransform3d, Ant::Math::TTransform<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FBox3f, Ant::Math::TBox<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FBox3d, Ant::Math::TBox<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FSphere3f, Ant::Math::TSphere<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FSphere3d, Ant::Math::TSphere<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FPlane4f, Ant::Math::TPlane<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FPlane4d, Ant::Math::TPlane<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FRay3f, Ant::Math::TRay<float>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::FRay3d, Ant::Math::TRay<double>>);
}

TEST_CASE("Template vectors and matrices preserve double precision behavior", "[Math][Templates]")
{
    const Ant::Math::TVector3<double> a(1.0 + 1.0e-12, 2.0, 3.0);
    const Ant::Math::TVector3<double> b(4.0, -5.0, 6.0);
    const Ant::Math::TVector3<double> cross = a.Cross(b);

    CHECK(a.X() == Catch::Approx(1.0 + 1.0e-12).margin(1.0e-15));
    CHECK(a.Dot(b) == Catch::Approx(12.0 + 4.0e-12).margin(1.0e-14));
    CHECK(cross.X() == Catch::Approx(27.0));
    CHECK(cross.Y() == Catch::Approx(6.0 - 6.0e-12).margin(1.0e-11));
    CHECK(cross.Z() == Catch::Approx(-13.0 - 5.0e-12).margin(1.0e-11));

    const Ant::Math::TMatrix4x4<double> combined =
        Ant::Math::TMatrix4x4<double>::Scale(Ant::Math::TVector3<double>(2.0, 3.0, 4.0))
        * Ant::Math::TMatrix4x4<double>::Translation(Ant::Math::TVector3<double>(10.0, 20.0, 30.0));
    const Ant::Math::TVector3<double> point = combined.TransformPoint(Ant::Math::TVector3<double>(1.0, 2.0, 3.0));

    CHECK(point.X() == Catch::Approx(12.0));
    CHECK(point.Y() == Catch::Approx(26.0));
    CHECK(point.Z() == Catch::Approx(42.0));
}

TEST_CASE("Template rotation transform and geometry work for double", "[Math][Templates]")
{
    const Ant::Math::TQuat<double> yaw = Ant::Math::TQuat<double>::FromAxisAngleDegrees(
        Ant::Math::TVector3<double>(0.0, 0.0, 1.0),
        90.0);
    const Ant::Math::TVector3<double> rotated = yaw.RotateVector(Ant::Math::TVector3<double>(1.0, 0.0, 0.0));

    CHECK(rotated.X() == Catch::Approx(0.0).margin(1.0e-12));
    CHECK(rotated.Y() == Catch::Approx(1.0).margin(1.0e-12));
    CHECK(rotated.Z() == Catch::Approx(0.0).margin(1.0e-12));

    const Ant::Math::TTransform<double> transform(
        Ant::Math::TVector3<double>(10.0, 20.0, 30.0),
        yaw,
        Ant::Math::TVector3<double>(2.0, 3.0, 4.0));
    const Ant::Math::TVector3<double> transformed = transform.TransformPoint(Ant::Math::TVector3<double>(1.0, 2.0, 3.0));

    CHECK(transformed.X() == Catch::Approx(4.0).margin(1.0e-12));
    CHECK(transformed.Y() == Catch::Approx(22.0).margin(1.0e-12));
    CHECK(transformed.Z() == Catch::Approx(42.0).margin(1.0e-12));

    const Ant::Math::TPlane<double> plane(Ant::Math::TVector3<double>(0.0, 0.0, 2.0), -4.0);
    CHECK(plane.Normal().IsNearlyEqual(Ant::Math::TVector3<double>(0.0, 0.0, 1.0)));
    CHECK(plane.Distance() == Catch::Approx(-2.0));

    const Ant::Math::TBox<double> box = Ant::Math::TBox<double>::FromCenterExtents(
        Ant::Math::TVector3<double>(10.0, 20.0, 30.0),
        Ant::Math::TVector3<double>(1.0, 2.0, 3.0));
    CHECK(box.Contains(Ant::Math::TVector3<double>(10.5, 21.5, 32.5)));
}

TEST_CASE("Precision casts bridge template aliases explicitly", "[Math][Templates][PrecisionCast]")
{
    const Ant::Math::Vector3f floatValue(1.25f, -2.5f, 3.75f);
    const Ant::Math::Vector3d widened = Ant::Math::ToVector3d(floatValue);
    const Ant::Math::Vector3f narrowed = Ant::Math::ToVector3f(widened);

    CHECK(widened.X() == Catch::Approx(1.25));
    CHECK(widened.Y() == Catch::Approx(-2.5));
    CHECK(widened.Z() == Catch::Approx(3.75));
    CHECK(narrowed.Z() == Catch::Approx(3.75f));
}
