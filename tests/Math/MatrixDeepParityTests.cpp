#include <Ant/Math/Matrix.h>

#include <catch_amalgamated.hpp>

#include <limits>

namespace
{
    void CheckVector3(const Ant::Math::Vector3& value, double x, double y, double z, double margin = 1.0e-8)
    {
        CHECK(value.X() == Catch::Approx(x).margin(margin));
        CHECK(value.Y() == Catch::Approx(y).margin(margin));
        CHECK(value.Z() == Catch::Approx(z).margin(margin));
    }

    void CheckMatrixNear(const Ant::Math::Matrix4x4& value, const Ant::Math::Matrix4x4& expected, double margin = 1.0e-8)
    {
        for (int row = 0; row < 4; ++row)
        {
            for (int column = 0; column < 4; ++column)
            {
                CHECK(value.At(row, column) == Catch::Approx(expected.At(row, column)).margin(margin));
            }
        }
    }
}

TEST_CASE("Matrix determinant and inverse match UE-style safe behavior", "[Math][Matrix][DeepParity]")
{
    const Ant::Math::Matrix4x4 matrix(
        2.0, 0.0, 0.0, 0.0,
        0.0, 3.0, 0.0, 0.0,
        0.0, 0.0, 4.0, 0.0,
        5.0, 6.0, 7.0, 1.0);

    CHECK(matrix.RotDeterminant() == Catch::Approx(24.0));
    CHECK(matrix.Determinant() == Catch::Approx(24.0));

    const Ant::Math::Matrix4x4 inverse = matrix.Inverse();
    CHECK((matrix * inverse).IsNearlyEqual(Ant::Math::Matrix4x4::Identity(), 1.0e-8));
    CHECK((inverse * matrix).IsNearlyEqual(Ant::Math::Matrix4x4::Identity(), 1.0e-8));
    CheckVector3(inverse.TransformPoint(matrix.TransformPoint(Ant::Math::Vector3(9.0, -4.0, 2.0))), 9.0, -4.0, 2.0);

    const Ant::Math::Matrix4x4 singular(
        1.0, 0.0, 0.0, 0.0,
        1.0, 0.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        0.0, 0.0, 0.0, 1.0);
    CHECK(singular.Inverse().IsNearlyEqual(Ant::Math::Matrix4x4::Identity()));
}

TEST_CASE("Matrix axis helpers expose row-vector basis semantics", "[Math][Matrix][DeepParity]")
{
    Ant::Math::Matrix4x4 matrix(
        2.0, 0.0, 0.0, 0.0,
        0.0, 3.0, 0.0, 0.0,
        0.0, 0.0, 4.0, 0.0,
        5.0, 6.0, 7.0, 1.0);

    CheckVector3(matrix.GetScaledAxis(Ant::Math::MatrixAxis::X), 2.0, 0.0, 0.0);
    CheckVector3(matrix.GetScaledAxis(Ant::Math::MatrixAxis::Y), 0.0, 3.0, 0.0);
    CheckVector3(matrix.GetScaledAxis(Ant::Math::MatrixAxis::Z), 0.0, 0.0, 4.0);
    CheckVector3(matrix.GetScaledAxis(Ant::Math::MatrixAxis::None), 0.0, 0.0, 0.0);
    CheckVector3(matrix.GetUnitAxis(Ant::Math::MatrixAxis::Y), 0.0, 1.0, 0.0);

    matrix.SetAxis(Ant::Math::MatrixAxis::Y, Ant::Math::Vector3(0.0, 10.0, 0.0));
    CheckVector3(matrix.GetScaledAxis(Ant::Math::MatrixAxis::Y), 0.0, 10.0, 0.0);
    CheckVector3(matrix.TransformVector(Ant::Math::Vector3(0.0, 1.0, 0.0)), 0.0, 10.0, 0.0);
}

TEST_CASE("Matrix scaling helpers remove and report basis scale", "[Math][Matrix][DeepParity]")
{
    Ant::Math::Matrix4x4 matrix(
        2.0, 0.0, 0.0, 0.0,
        0.0, 3.0, 0.0, 0.0,
        0.0, 0.0, 4.0, 0.0,
        5.0, 6.0, 7.0, 1.0);

    CheckVector3(matrix.GetScaleVector(), 2.0, 3.0, 4.0);
    CHECK(matrix.GetMaximumAxisScale() == Catch::Approx(4.0));
    CHECK(matrix.GetMinimumAxisScale() == Catch::Approx(2.0));

    const Ant::Math::Vector3 scale = matrix.ExtractScaling();
    CheckVector3(scale, 2.0, 3.0, 4.0);
    CheckVector3(matrix.GetScaleVector(), 1.0, 1.0, 1.0);
    CheckVector3(matrix.GetScaledAxis(Ant::Math::MatrixAxis::X), 1.0, 0.0, 0.0);
    CheckVector3(matrix.GetScaledAxis(Ant::Math::MatrixAxis::Y), 0.0, 1.0, 0.0);
    CheckVector3(matrix.GetScaledAxis(Ant::Math::MatrixAxis::Z), 0.0, 0.0, 1.0);

    Ant::Math::Matrix4x4 removed = Ant::Math::Matrix4x4::Scale(Ant::Math::Vector3(2.0, 3.0, 4.0));
    removed.RemoveScaling();
    CHECK(removed.IsNearlyEqual(Ant::Math::Matrix4x4::Identity()));
}

TEST_CASE("Matrix NaN checks and mirror axis operation match UE surface", "[Math][Matrix][DeepParity]")
{
    Ant::Math::Matrix4x4 invalid = Ant::Math::Matrix4x4::Identity();
    invalid.Set(1, 2, std::numeric_limits<double>::quiet_NaN());
    CHECK(invalid.ContainsNaN());
    CHECK(invalid.Inverse().IsNearlyEqual(Ant::Math::Matrix4x4::Identity()));

    Ant::Math::Matrix4x4 mirrored = Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(1.0, 2.0, 3.0));
    mirrored.Mirror(Ant::Math::MatrixAxis::X, Ant::Math::MatrixAxis::Y);

    const Ant::Math::Matrix4x4 expected(
        -1.0, 0.0, 0.0, 0.0,
        0.0, -1.0, 0.0, 0.0,
        0.0, 0.0, 1.0, 0.0,
        -1.0, 2.0, 3.0, 1.0);
    CheckMatrixNear(mirrored, expected);
    CheckVector3(mirrored.TransformPoint(Ant::Math::Vector3(1.0, 1.0, 1.0)), -2.0, 1.0, 4.0);
}
