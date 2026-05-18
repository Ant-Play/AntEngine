#include <Ant/Math/Matrix.h>

#include <catch_amalgamated.hpp>

namespace
{
    void CheckVector3(const Ant::Math::Vector3& value, float x, float y, float z)
    {
        CHECK(value.X() == Catch::Approx(x).margin(0.00001f));
        CHECK(value.Y() == Catch::Approx(y).margin(0.00001f));
        CHECK(value.Z() == Catch::Approx(z).margin(0.00001f));
    }
}

TEST_CASE("Matrix3x3 constructs zero and identity matrices", "[Math][Matrix3x3]")
{
    const Ant::Math::Matrix3x3 zero;
    const Ant::Math::Matrix3x3 identity = Ant::Math::Matrix3x3::Identity();

    CHECK(zero.At(0, 0) == Catch::Approx(0.0f));
    CHECK(zero.At(2, 2) == Catch::Approx(0.0f));

    CHECK(identity.At(0, 0) == Catch::Approx(1.0f));
    CHECK(identity.At(1, 1) == Catch::Approx(1.0f));
    CHECK(identity.At(2, 2) == Catch::Approx(1.0f));
    CHECK(identity.At(0, 1) == Catch::Approx(0.0f));
}

TEST_CASE("Matrix3x3 supports At Set transpose multiply and vector transform", "[Math][Matrix3x3]")
{
    Ant::Math::Matrix3x3 matrix(
        1.0f, 2.0f, 3.0f,
        4.0f, 5.0f, 6.0f,
        7.0f, 8.0f, 9.0f);

    matrix.Set(1, 2, 10.0f);
    CHECK(matrix.At(1, 2) == Catch::Approx(10.0f));

    const Ant::Math::Matrix3x3 transposed = matrix.Transposed();
    CHECK(transposed.At(2, 1) == Catch::Approx(10.0f));
    CHECK(transposed.At(0, 2) == Catch::Approx(7.0f));

    const Ant::Math::Matrix3x3 other(
        9.0f, 8.0f, 7.0f,
        6.0f, 5.0f, 4.0f,
        3.0f, 2.0f, 1.0f);
    const Ant::Math::Matrix3x3 product = matrix * other;

    CHECK(product.At(0, 0) == Catch::Approx(30.0f));
    CHECK(product.At(1, 1) == Catch::Approx(77.0f));
    CHECK(product.At(2, 2) == Catch::Approx(90.0f));

    CheckVector3(matrix.TransformVector(Ant::Math::Vector3(1.0f, 2.0f, 3.0f)), 30.0f, 36.0f, 50.0f);
}

TEST_CASE("Matrix4x4 constructs zero and identity matrices", "[Math][Matrix4x4]")
{
    const Ant::Math::Matrix4x4 zero;
    const Ant::Math::Matrix4x4 identity = Ant::Math::Matrix4x4::Identity();

    CHECK(zero.At(0, 0) == Catch::Approx(0.0f));
    CHECK(zero.At(3, 3) == Catch::Approx(0.0f));

    CHECK(identity.At(0, 0) == Catch::Approx(1.0f));
    CHECK(identity.At(1, 1) == Catch::Approx(1.0f));
    CHECK(identity.At(2, 2) == Catch::Approx(1.0f));
    CHECK(identity.At(3, 3) == Catch::Approx(1.0f));
    CHECK(identity.At(2, 3) == Catch::Approx(0.0f));
}

TEST_CASE("Matrix4x4 supports At Set transpose multiply and row-vector transforms", "[Math][Matrix4x4]")
{
    Ant::Math::Matrix4x4 matrix(
        1.0f, 2.0f, 3.0f, 4.0f,
        5.0f, 6.0f, 7.0f, 8.0f,
        9.0f, 10.0f, 11.0f, 12.0f,
        13.0f, 14.0f, 15.0f, 16.0f);

    matrix.Set(2, 3, 20.0f);
    CHECK(matrix.At(2, 3) == Catch::Approx(20.0f));

    const Ant::Math::Matrix4x4 transposed = matrix.Transposed();
    CHECK(transposed.At(3, 2) == Catch::Approx(20.0f));
    CHECK(transposed.At(0, 3) == Catch::Approx(13.0f));

    const Ant::Math::Matrix4x4 other(
        2.0f, 0.0f, 1.0f, 0.0f,
        -1.0f, 3.0f, 0.0f, 2.0f,
        4.0f, 1.0f, -2.0f, 0.0f,
        0.0f, 5.0f, 1.0f, 1.0f);
    const Ant::Math::Matrix4x4 product = matrix * other;
    CHECK(product.At(0, 0) == Catch::Approx(12.0f));
    CHECK(product.At(1, 3) == Catch::Approx(20.0f));
    CHECK(product.At(2, 2) == Catch::Approx(7.0f));
    CHECK(product.At(3, 1) == Catch::Approx(137.0f));

    CheckVector3(matrix.TransformVector(Ant::Math::Vector3(1.0f, 2.0f, 3.0f)), 38.0f, 44.0f, 50.0f);
    CheckVector3(matrix.TransformPoint(Ant::Math::Vector3(1.0f, 2.0f, 3.0f)), 51.0f / 96.0f, 58.0f / 96.0f, 65.0f / 96.0f);
}

TEST_CASE("Matrix4x4 translates scales and rotates with row-vector semantics", "[Math][Matrix4x4]")
{
    const Ant::Math::Vector3 point(1.0f, 2.0f, 3.0f);

    CheckVector3(Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(10.0f, 20.0f, 30.0f)).TransformPoint(point), 11.0f, 22.0f, 33.0f);
    CheckVector3(Ant::Math::Matrix4x4::Scale(Ant::Math::Vector3(2.0f, 3.0f, 4.0f)).TransformPoint(point), 2.0f, 6.0f, 12.0f);

    const Ant::Math::Matrix4x4 yaw = Ant::Math::Matrix4x4::RotationYawPitchRollDegrees(90.0f, 0.0f, 0.0f);
    const Ant::Math::Matrix4x4 pitch = Ant::Math::Matrix4x4::RotationYawPitchRollDegrees(0.0f, 90.0f, 0.0f);
    const Ant::Math::Matrix4x4 roll = Ant::Math::Matrix4x4::RotationYawPitchRollDegrees(0.0f, 0.0f, 90.0f);
    const Ant::Math::Matrix4x4 yawPitch = Ant::Math::Matrix4x4::RotationYawPitchRollDegrees(90.0f, 90.0f, 0.0f);
    CheckVector3(yaw.TransformVector(Ant::Math::Vector3(1.0f, 0.0f, 0.0f)), 0.0f, 1.0f, 0.0f);
    CheckVector3(pitch.TransformVector(Ant::Math::Vector3(0.0f, 0.0f, 1.0f)), 1.0f, 0.0f, 0.0f);
    CheckVector3(roll.TransformVector(Ant::Math::Vector3(0.0f, 1.0f, 0.0f)), 0.0f, 0.0f, 1.0f);
    CheckVector3(yawPitch.TransformVector(Ant::Math::Vector3(1.0f, 0.0f, 0.0f)), 0.0f, 0.0f, -1.0f);
}

TEST_CASE("Matrix4x4 divides projective points with small non-zero w", "[Math][Matrix4x4]")
{
    const Ant::Math::Matrix4x4 projectionLike(
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0001f, 0.0002f, 0.0003f, 0.00005f);

    CheckVector3(projectionLike.TransformPoint(Ant::Math::Vector3::Zero()), 2.0f, 4.0f, 6.0f);
}

TEST_CASE("Matrix4x4 builds left-handed D3D projection matrices", "[Math][Matrix4x4]")
{
    const Ant::Math::Matrix4x4 perspective = Ant::Math::Matrix4x4::PerspectiveFovLH(90.0f, 2.0f, 0.5f, 100.5f);

    CHECK(perspective.At(0, 0) == Catch::Approx(0.5f));
    CHECK(perspective.At(1, 1) == Catch::Approx(1.0f));
    CHECK(perspective.At(2, 2) == Catch::Approx(1.005f));
    CHECK(perspective.At(2, 3) == Catch::Approx(1.0f));
    CHECK(perspective.At(3, 2) == Catch::Approx(-0.5025f));
    CHECK(perspective.At(3, 3) == Catch::Approx(0.0f));

    const Ant::Math::Matrix4x4 orthographic = Ant::Math::Matrix4x4::OrthographicLH(8.0f, 4.0f, 0.5f, 100.5f);
    CHECK(orthographic.At(0, 0) == Catch::Approx(0.25f));
    CHECK(orthographic.At(1, 1) == Catch::Approx(0.5f));
    CHECK(orthographic.At(2, 2) == Catch::Approx(0.01f));
    CHECK(orthographic.At(3, 2) == Catch::Approx(-0.005f));
    CHECK(orthographic.At(3, 3) == Catch::Approx(1.0f));
}

TEST_CASE("Matrix4x4 LookAtLH maps forward to positive view-space Z", "[Math][Matrix4x4]")
{
    const Ant::Math::Matrix4x4 view = Ant::Math::Matrix4x4::LookAtLH(
        Ant::Math::Vector3(0.0f, 0.0f, -5.0f),
        Ant::Math::Vector3(0.0f, 0.0f, 0.0f),
        Ant::Math::Vector3(0.0f, 1.0f, 0.0f));

    CheckVector3(view.TransformPoint(Ant::Math::Vector3(0.0f, 0.0f, -5.0f)), 0.0f, 0.0f, 0.0f);
    CheckVector3(view.TransformPoint(Ant::Math::Vector3(0.0f, 0.0f, 0.0f)), 0.0f, 0.0f, 5.0f);
    CheckVector3(view.TransformVector(Ant::Math::Vector3(0.0f, 0.0f, 1.0f)), 0.0f, 0.0f, 1.0f);
}
