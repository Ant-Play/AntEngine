#include "Math/Quaternion.h"

#include <catch_amalgamated.hpp>

TEST_CASE("Vector parity covers grid, cube, reciprocal, mirror and 2D angle helpers", "[Math][VectorParity]")
{
    CHECK(Ant::Math::Vector3(12.0, -2.4, 7.0).GridSnap(5.0).IsNearlyEqual(Ant::Math::Vector3(10.0, 0.0, 5.0)));
    CHECK(Ant::Math::Vector3(2.0, -7.0, 10.0).BoundToCube(5.0).IsNearlyEqual(Ant::Math::Vector3(2.0, -5.0, 5.0)));

    const Ant::Math::Vector3 reciprocal = Ant::Math::Vector3(2.0, -4.0, 0.0).Reciprocal();
    CHECK(reciprocal.X() == Catch::Approx(0.5));
    CHECK(reciprocal.Y() == Catch::Approx(-0.25));
    CHECK(reciprocal.Z() > 1.0e30);

    CHECK(Ant::Math::Vector3(1.0, -1.0, 0.0).MirrorByVector(Ant::Math::Vector3(0.0, 1.0, 0.0)).IsNearlyEqual(Ant::Math::Vector3(1.0, 1.0, 0.0)));
    CHECK(Ant::Math::Vector3(1.0, 0.0, 99.0).CosineAngle2D(Ant::Math::Vector3(0.0, 1.0, 0.0)) == Catch::Approx(0.0).margin(0.000001));
    CHECK(Ant::Math::Vector3(1.0, 0.0, 99.0).CosineAngle2D(Ant::Math::Vector3(1.0, 0.0, -5.0)) == Catch::Approx(1.0).margin(0.000001));
}

TEST_CASE("Vector parity covers spherical, heading and orientation helpers", "[Math][VectorParity]")
{
    CHECK(Ant::Math::Vector3(0.0, 0.0, 1.0).UnitCartesianToSpherical().IsNearlyEqual(Ant::Math::Vector2(0.0, 0.0)));

    const Ant::Math::Vector2 sphericalY = Ant::Math::Vector3(0.0, 1.0, 0.0).UnitCartesianToSpherical();
    CHECK(sphericalY.X() == Catch::Approx(Ant::Math::HalfPi).margin(0.000001));
    CHECK(sphericalY.Y() == Catch::Approx(Ant::Math::HalfPi).margin(0.000001));

    CHECK(Ant::Math::Vector3(1.0, 0.0, 42.0).HeadingAngle() == Catch::Approx(0.0).margin(0.000001));
    CHECK(Ant::Math::Vector3(0.0, 1.0, 42.0).HeadingAngle() == Catch::Approx(Ant::Math::HalfPi).margin(0.000001));
    CHECK(Ant::Math::Vector3(0.0, -1.0, 42.0).HeadingAngle() == Catch::Approx(-Ant::Math::HalfPi).margin(0.000001));

    const Ant::Math::Rotator orientation = Ant::Math::Vector3(1.0, 1.0, 1.0).ToOrientationRotator();
    CHECK(orientation.Yaw() == Catch::Approx(45.0).margin(0.000001));
    CHECK(orientation.Pitch() == Catch::Approx(35.26438968).margin(0.000001));
    CHECK(orientation.Roll() == Catch::Approx(0.0).margin(0.000001));

    const Ant::Math::Quaternion quat = Ant::Math::Vector3(0.0, 1.0, 0.0).ToOrientationQuat();
    CHECK(quat.RotateVector(Ant::Math::Vector3(1.0, 0.0, 0.0)).IsNearlyEqual(Ant::Math::Vector3(0.0, 1.0, 0.0), 0.000001));
}

TEST_CASE("Vector parity exposes UE-style synonym helpers", "[Math][VectorParity]")
{
    const Ant::Math::Vector2 v2(3.0, 4.0);
    CHECK(v2.Size() == Catch::Approx(5.0));
    CHECK(v2.SizeSquared() == Catch::Approx(25.0));
    CHECK(Ant::Math::Vector2::Dist(v2, Ant::Math::Vector2::Zero()) == Catch::Approx(5.0));
    CHECK(Ant::Math::Vector2::DistSquared(v2, Ant::Math::Vector2::Zero()) == Catch::Approx(25.0));
    CHECK(v2.Equals(Ant::Math::Vector2(3.0 + 1.0e-10, 4.0 - 1.0e-10), 1.0e-8));
    CHECK(Ant::Math::Vector2::Zero().IsZero());
    CHECK(Ant::Math::Vector2(1.0, 0.0).IsUnit());
    CHECK(Ant::Math::Vector2(5.0, 5.0).AllComponentsEqual());
    CHECK(v2.GetSafeNormal().IsNearlyEqual(Ant::Math::Vector2(0.6, 0.8), 1.0e-8));
    CHECK(Ant::Math::Vector2::Zero().GetSafeNormal(1.0e-8, Ant::Math::Vector2::UnitX()).IsNearlyEqual(Ant::Math::Vector2::UnitX()));

    Ant::Math::Vector3 v3(0.0, 3.0, 4.0);
    CHECK(v3.Size() == Catch::Approx(5.0));
    CHECK(v3.SizeSquared() == Catch::Approx(25.0));
    CHECK(Ant::Math::Vector3::Dist(v3, Ant::Math::Vector3::Zero()) == Catch::Approx(5.0));
    CHECK(Ant::Math::Vector3::DistSquared(v3, Ant::Math::Vector3::Zero()) == Catch::Approx(25.0));
    CHECK(v3.Equals(Ant::Math::Vector3(0.0, 3.0, 4.0)));
    CHECK_FALSE(v3.IsZero());
    CHECK(Ant::Math::Vector3::UnitZ().IsUnit());
    CHECK(Ant::Math::Vector3(7.0, 7.0, 7.0).AllComponentsEqual());
    CHECK(v3.GetSafeNormal().IsNearlyEqual(Ant::Math::Vector3(0.0, 0.6, 0.8), 1.0e-8));
    CHECK(v3.Normalize());
    CHECK(v3.IsUnit(1.0e-8));

    Ant::Math::Vector4 v4(1.0, 1.0, 1.0, 1.0);
    CHECK(v4.Size() == Catch::Approx(2.0));
    CHECK(v4.SizeSquared() == Catch::Approx(4.0));
    CHECK(Ant::Math::Vector4::Dist(v4, Ant::Math::Vector4::Zero()) == Catch::Approx(2.0));
    CHECK(Ant::Math::Vector4::DistSquared(v4, Ant::Math::Vector4::Zero()) == Catch::Approx(4.0));
    CHECK(v4.Equals(Ant::Math::Vector4::OneVector()));
    CHECK(v4.IsUnit() == false);
    CHECK(v4.AllComponentsEqual());
    CHECK(v4.GetSafeNormal().IsNearlyEqual(Ant::Math::Vector4(0.5, 0.5, 0.5, 0.5), 1.0e-8));
}
