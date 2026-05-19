#include <Ant/Math/MatrixTypes.h>

#include <catch_amalgamated.hpp>

namespace
{
    void CheckPlaneDistance(const Ant::Math::Plane& plane, const Ant::Math::Vector3& point, double expected)
    {
        CHECK(plane.SignedDistanceTo(point) == Catch::Approx(expected).margin(1.0e-8));
    }
}

TEST_CASE("Reversed-Z perspective maps near depth to one and far depth to zero", "[Math][Projection]")
{
    const Ant::Math::Matrix4x4 projection = Ant::Math::Matrix4x4::ReversedZPerspectiveFovLH(90.0, 2.0, 0.5, 100.5);

    CHECK(projection.At(0, 0) == Catch::Approx(0.5));
    CHECK(projection.At(1, 1) == Catch::Approx(1.0));
    CHECK(projection.At(2, 2) == Catch::Approx(-0.005));
    CHECK(projection.At(2, 3) == Catch::Approx(1.0));
    CHECK(projection.At(3, 2) == Catch::Approx(0.5025));
    CHECK(projection.At(3, 3) == Catch::Approx(0.0));

    CHECK(projection.TransformPoint(Ant::Math::Vector3(0.0, 0.0, 0.5)).Z() == Catch::Approx(1.0));
    CHECK(projection.TransformPoint(Ant::Math::Vector3(0.0, 0.0, 100.5)).Z() == Catch::Approx(0.0).margin(1.0e-12));

    const Ant::Math::ReversedZPerspectiveMatrix wrapper(90.0, 2.0, 0.5, 100.5);
    CHECK(wrapper.ToMatrix4x4().IsNearlyEqual(projection));
}

TEST_CASE("Reversed-Z orthographic matrices support centered and off-center volumes", "[Math][Projection]")
{
    const Ant::Math::Matrix4x4 orthographic = Ant::Math::Matrix4x4::ReversedZOrthographicLH(8.0, 4.0, 0.5, 100.5);

    CHECK(orthographic.At(0, 0) == Catch::Approx(0.25));
    CHECK(orthographic.At(1, 1) == Catch::Approx(0.5));
    CHECK(orthographic.At(2, 2) == Catch::Approx(-0.01));
    CHECK(orthographic.At(3, 2) == Catch::Approx(1.005));
    CHECK(orthographic.At(3, 3) == Catch::Approx(1.0));
    CHECK(orthographic.TransformPoint(Ant::Math::Vector3(0.0, 0.0, 0.5)).Z() == Catch::Approx(1.0));
    CHECK(orthographic.TransformPoint(Ant::Math::Vector3(0.0, 0.0, 100.5)).Z() == Catch::Approx(0.0).margin(1.0e-12));

    const Ant::Math::Matrix4x4 offCenter = Ant::Math::Matrix4x4::ReversedZOrthographicOffCenterLH(-2.0, 6.0, -1.0, 3.0, 0.5, 100.5);
    CHECK(offCenter.TransformPoint(Ant::Math::Vector3(-2.0, -1.0, 0.5)).IsNearlyEqual(Ant::Math::Vector3(-1.0, -1.0, 1.0)));
    CHECK(offCenter.TransformPoint(Ant::Math::Vector3(6.0, 3.0, 100.5)).IsNearlyEqual(Ant::Math::Vector3(1.0, 1.0, 0.0)));

    const Ant::Math::ReversedZOrthoMatrix wrapper(8.0, 4.0, 0.5, 100.5);
    CHECK(wrapper.ToMatrix4x4().IsNearlyEqual(orthographic));
}

TEST_CASE("Matrix extracts reversed-Z frustum planes using Ant plane convention", "[Math][Projection]")
{
    const Ant::Math::Matrix4x4 projection = Ant::Math::Matrix4x4::ReversedZPerspectiveFovLH(90.0, 1.0, 1.0, 10.0);

    Ant::Math::Plane nearPlane;
    Ant::Math::Plane farPlane;
    Ant::Math::Plane leftPlane;
    Ant::Math::Plane rightPlane;
    Ant::Math::Plane topPlane;
    Ant::Math::Plane bottomPlane;

    CHECK(projection.GetFrustumNearPlane(nearPlane));
    CHECK(projection.GetFrustumFarPlane(farPlane));
    CHECK(projection.GetFrustumLeftPlane(leftPlane));
    CHECK(projection.GetFrustumRightPlane(rightPlane));
    CHECK(projection.GetFrustumTopPlane(topPlane));
    CHECK(projection.GetFrustumBottomPlane(bottomPlane));

    CheckPlaneDistance(nearPlane, Ant::Math::Vector3(0.0, 0.0, 1.0), 0.0);
    CHECK(nearPlane.SignedDistanceTo(Ant::Math::Vector3(0.0, 0.0, 5.0)) > 0.0);
    CheckPlaneDistance(farPlane, Ant::Math::Vector3(0.0, 0.0, 10.0), 0.0);
    CHECK(farPlane.SignedDistanceTo(Ant::Math::Vector3(0.0, 0.0, 5.0)) > 0.0);

    CheckPlaneDistance(leftPlane, Ant::Math::Vector3(-5.0, 0.0, 5.0), 0.0);
    CheckPlaneDistance(rightPlane, Ant::Math::Vector3(5.0, 0.0, 5.0), 0.0);
    CheckPlaneDistance(topPlane, Ant::Math::Vector3(0.0, 5.0, 5.0), 0.0);
    CheckPlaneDistance(bottomPlane, Ant::Math::Vector3(0.0, -5.0, 5.0), 0.0);
}

TEST_CASE("Clip projection matrix maps the supplied camera-space plane to clip-space near depth", "[Math][Projection]")
{
    const Ant::Math::Matrix4x4 projection = Ant::Math::Matrix4x4::PerspectiveFovLH(90.0, 1.0, 1.0, 10.0);
    const Ant::Math::Plane clipPlane(Ant::Math::Vector3(0.0, 0.0, 1.0), -2.0);
    const Ant::Math::ClipProjectionMatrix clipped(projection, clipPlane);

    const Ant::Math::Matrix4x4 clippedMatrix = clipped.ToMatrix4x4();
    CHECK(clippedMatrix.At(2, 2) == Catch::Approx(5.0 / 6.0));
    CHECK(clippedMatrix.At(3, 2) == Catch::Approx(-5.0 / 3.0));
    CHECK(clippedMatrix.TransformPoint(Ant::Math::Vector3(0.0, 0.0, 2.0)).Z() == Catch::Approx(0.0).margin(1.0e-12));
}
