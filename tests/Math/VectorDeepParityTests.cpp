#include <Ant/Math/Geometry.h>
#include <Ant/Math/Vector.h>

#include <catch_amalgamated.hpp>

#include <limits>

TEST_CASE("Vector deep parity exposes UE-style axis constants", "[Math][Vector][DeepParity]")
{
    CHECK(Ant::Math::Vector3::ZeroVector().IsNearlyEqual(Ant::Math::Vector3(0.0, 0.0, 0.0)));
    CHECK(Ant::Math::Vector3::OneVector().IsNearlyEqual(Ant::Math::Vector3(1.0, 1.0, 1.0)));
    CHECK(Ant::Math::Vector3::ForwardVector().IsNearlyEqual(Ant::Math::Vector3(1.0, 0.0, 0.0)));
    CHECK(Ant::Math::Vector3::BackwardVector().IsNearlyEqual(Ant::Math::Vector3(-1.0, 0.0, 0.0)));
    CHECK(Ant::Math::Vector3::RightVector().IsNearlyEqual(Ant::Math::Vector3(0.0, 1.0, 0.0)));
    CHECK(Ant::Math::Vector3::LeftVector().IsNearlyEqual(Ant::Math::Vector3(0.0, -1.0, 0.0)));
    CHECK(Ant::Math::Vector3::UpVector().IsNearlyEqual(Ant::Math::Vector3(0.0, 0.0, 1.0)));
    CHECK(Ant::Math::Vector3::DownVector().IsNearlyEqual(Ant::Math::Vector3(0.0, 0.0, -1.0)));
    CHECK(Ant::Math::Vector3::XAxisVector().IsNearlyEqual(Ant::Math::Vector3::UnitX()));
    CHECK(Ant::Math::Vector3::YAxisVector().IsNearlyEqual(Ant::Math::Vector3::UnitY()));
    CHECK(Ant::Math::Vector3::ZAxisVector().IsNearlyEqual(Ant::Math::Vector3::UnitZ()));
}

TEST_CASE("Vector deep parity detects NaN across vector dimensions", "[Math][Vector][DeepParity]")
{
    const double nan = std::numeric_limits<double>::quiet_NaN();
    const double infinity = std::numeric_limits<double>::infinity();

    CHECK_FALSE(Ant::Math::Vector2(1.0, 2.0).ContainsNaN());
    CHECK(Ant::Math::Vector2(1.0, nan).ContainsNaN());
    CHECK(Ant::Math::Vector3(nan, 2.0, 3.0).ContainsNaN());
    CHECK(Ant::Math::Vector4(1.0, 2.0, 3.0, nan).ContainsNaN());
    CHECK(Ant::Math::Vector2(infinity, 2.0).ContainsNaN());
    CHECK(Ant::Math::Vector3(1.0, -infinity, 3.0).ContainsNaN());
    CHECK(Ant::Math::Vector4(1.0, 2.0, 3.0, infinity).ContainsNaN());
}

TEST_CASE("Vector deep parity projects vectors onto axes and planes", "[Math][Vector][DeepParity]")
{
    const Ant::Math::Vector3 point(8.0, 4.0, 2.0);
    CHECK(point.Projection().IsNearlyEqual(Ant::Math::Vector3(4.0, 2.0, 1.0)));

    const Ant::Math::Vector3 projected = Ant::Math::Vector3(3.0, 4.0, 0.0).ProjectOnTo(Ant::Math::Vector3(2.0, 0.0, 0.0));
    CHECK(projected.IsNearlyEqual(Ant::Math::Vector3(3.0, 0.0, 0.0)));

    const Ant::Math::Vector3 normalProjected = Ant::Math::Vector3(3.0, 4.0, 5.0).ProjectOnToNormal(Ant::Math::Vector3::UnitZ());
    CHECK(normalProjected.IsNearlyEqual(Ant::Math::Vector3(0.0, 0.0, 5.0)));

    const Ant::Math::Plane plane(Ant::Math::Vector3(0.0, 0.0, 2.0), Ant::Math::Vector3::UnitZ());
    CHECK(Ant::Math::Vector3::PointPlaneProject(Ant::Math::Vector3(1.0, 2.0, 9.0), plane).IsNearlyEqual(Ant::Math::Vector3(1.0, 2.0, 2.0)));
    CHECK(Ant::Math::Vector3::PointPlaneProject(Ant::Math::Vector3(1.0, 2.0, 9.0), Ant::Math::Vector3(0.0, 0.0, 2.0), Ant::Math::Vector3::UnitZ()).IsNearlyEqual(Ant::Math::Vector3(1.0, 2.0, 2.0)));
    CHECK(Ant::Math::Vector3::PointPlaneProject(
              Ant::Math::Vector3(1.0, 2.0, 9.0),
              Ant::Math::Vector3::ZeroVector(),
              Ant::Math::Vector3::UnitX(),
              Ant::Math::Vector3::UnitY())
              .IsNearlyEqual(Ant::Math::Vector3(1.0, 2.0, 0.0)));
    CHECK(Ant::Math::Vector3::VectorPlaneProject(Ant::Math::Vector3(3.0, 4.0, 5.0), Ant::Math::Vector3::UnitZ()).IsNearlyEqual(Ant::Math::Vector3(3.0, 4.0, 0.0)));
}

TEST_CASE("Vector deep parity mirrors by planes and builds orthonormal bases", "[Math][Vector][DeepParity]")
{
    const Ant::Math::Plane plane(Ant::Math::Vector3::ZeroVector(), Ant::Math::Vector3::UnitZ());
    CHECK(Ant::Math::Vector3(1.0, 2.0, 3.0).MirrorByPlane(plane).IsNearlyEqual(Ant::Math::Vector3(1.0, 2.0, -3.0)));

    Ant::Math::Vector3 axis1;
    Ant::Math::Vector3 axis2;
    Ant::Math::Vector3::UnitZ().FindBestAxisVectors(axis1, axis2);
    CHECK(axis1.Length() == Catch::Approx(1.0).margin(1.0e-8));
    CHECK(axis2.Length() == Catch::Approx(1.0).margin(1.0e-8));
    CHECK(axis1.Dot(Ant::Math::Vector3::UnitZ()) == Catch::Approx(0.0).margin(1.0e-8));
    CHECK(axis2.Dot(Ant::Math::Vector3::UnitZ()) == Catch::Approx(0.0).margin(1.0e-8));
    CHECK(axis1.Dot(axis2) == Catch::Approx(0.0).margin(1.0e-8));

    Ant::Math::Vector3 xAxis(1.0, 1.0, 0.0);
    Ant::Math::Vector3 yAxis(0.0, 2.0, 1.0);
    Ant::Math::Vector3 zAxis(0.0, 0.0, 3.0);
    Ant::Math::Vector3::CreateOrthonormalBasis(xAxis, yAxis, zAxis);

    CHECK(xAxis.Length() == Catch::Approx(1.0).margin(1.0e-8));
    CHECK(yAxis.Length() == Catch::Approx(1.0).margin(1.0e-8));
    CHECK(zAxis.Length() == Catch::Approx(1.0).margin(1.0e-8));
    CHECK(xAxis.Dot(yAxis) == Catch::Approx(0.0).margin(1.0e-8));
    CHECK(xAxis.Dot(zAxis) == Catch::Approx(0.0).margin(1.0e-8));
    CHECK(yAxis.Dot(zAxis) == Catch::Approx(0.0).margin(1.0e-8));
}
