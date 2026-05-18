#include <Ant/Math/DoubleMath.h>

#include <catch_amalgamated.hpp>

namespace
{
    void CheckDoubleVector3(const Ant::Math::DoubleVector3& value, double x, double y, double z)
    {
        CHECK(value.X() == Catch::Approx(x).margin(1.0e-12));
        CHECK(value.Y() == Catch::Approx(y).margin(1.0e-12));
        CHECK(value.Z() == Catch::Approx(z).margin(1.0e-12));
    }
}

TEST_CASE("DoubleVector types preserve double precision arithmetic", "[Math][Double]")
{
    const Ant::Math::DoubleVector2 v2(1.0 + 1.0e-12, -2.0);
    const Ant::Math::DoubleVector3 a(1.0, 2.0, 3.0);
    const Ant::Math::DoubleVector3 b(4.0, -5.0, 6.0);
    const Ant::Math::DoubleVector4 v4(1.0, -2.0, 3.0, -4.0);

    CHECK(v2.X() == Catch::Approx(1.0 + 1.0e-12).margin(1.0e-15));
    CHECK((v2 + Ant::Math::DoubleVector2(2.0, 3.0)).Y() == Catch::Approx(1.0));
    CHECK(v2.Dot(Ant::Math::DoubleVector2(2.0, 4.0)) == Catch::Approx(-6.0 + 2.0e-12).margin(1.0e-15));
    CHECK(a.Dot(b) == Catch::Approx(12.0));
    CheckDoubleVector3(a.Cross(b), 27.0, 6.0, -13.0);
    CHECK(v4.Dot(Ant::Math::DoubleVector4(2.0, 3.0, 4.0, 5.0)) == Catch::Approx(-12.0));
    CHECK(Ant::Math::DoubleVector3::Zero().IsNearlyZero());
}

TEST_CASE("DoubleVector normalizes and converts to float vectors explicitly", "[Math][Double]")
{
    const Ant::Math::DoubleVector3 value(2.0, -3.0, 6.0);
    const Ant::Math::DoubleVector3 normalized = value.Normalized();
    const Ant::Math::Vector3 floatVector = value.ToVector3();
    const Ant::Math::DoubleVector3 roundTrip = Ant::Math::DoubleVector3::FromVector3(floatVector);

    CHECK(value.LengthSquared() == Catch::Approx(49.0));
    CHECK(value.Length() == Catch::Approx(7.0));
    CheckDoubleVector3(normalized, 2.0 / 7.0, -3.0 / 7.0, 6.0 / 7.0);
    CHECK(Ant::Math::DoubleVector3::Zero().Normalized().IsNearlyZero());
    CHECK(floatVector.X() == Catch::Approx(2.0f));
    CHECK(floatVector.Y() == Catch::Approx(-3.0f));
    CHECK(floatVector.Z() == Catch::Approx(6.0f));
    CheckDoubleVector3(roundTrip, 2.0, -3.0, 6.0);
}

TEST_CASE("DoubleMatrix4x4 supports identity multiply and row-vector transforms", "[Math][Double]")
{
    const Ant::Math::DoubleMatrix4x4 identity = Ant::Math::DoubleMatrix4x4::Identity();
    const Ant::Math::DoubleMatrix4x4 translation = Ant::Math::DoubleMatrix4x4::Translation(Ant::Math::DoubleVector3(10.0, 20.0, 30.0));
    const Ant::Math::DoubleMatrix4x4 scale = Ant::Math::DoubleMatrix4x4::Scale(Ant::Math::DoubleVector3(2.0, 3.0, 4.0));
    const Ant::Math::DoubleMatrix4x4 combined = scale * translation;

    CHECK(identity.At(0, 0) == Catch::Approx(1.0));
    CHECK(identity.At(3, 3) == Catch::Approx(1.0));
    CheckDoubleVector3(identity.TransformPoint(Ant::Math::DoubleVector3(1.0, 2.0, 3.0)), 1.0, 2.0, 3.0);
    CheckDoubleVector3(translation.TransformPoint(Ant::Math::DoubleVector3(1.0, 2.0, 3.0)), 11.0, 22.0, 33.0);
    CheckDoubleVector3(scale.TransformVector(Ant::Math::DoubleVector3(1.0, 2.0, 3.0)), 2.0, 6.0, 12.0);
    CheckDoubleVector3(combined.TransformPoint(Ant::Math::DoubleVector3(1.0, 2.0, 3.0)), 12.0, 26.0, 42.0);
}

TEST_CASE("DoubleMatrix4x4 converts to float matrix explicitly", "[Math][Double]")
{
    const Ant::Math::DoubleMatrix4x4 matrix(
        1.0, 2.0, 3.0, 4.0,
        5.0, 6.0, 7.0, 8.0,
        9.0, 10.0, 11.0, 12.0,
        13.0, 14.0, 15.0, 16.0);
    const Ant::Math::Matrix4x4 floatMatrix = matrix.ToMatrix4x4();

    CHECK(floatMatrix.At(0, 0) == Catch::Approx(1.0f));
    CHECK(floatMatrix.At(2, 3) == Catch::Approx(12.0f));
    CHECK(floatMatrix.At(3, 2) == Catch::Approx(15.0f));
}
