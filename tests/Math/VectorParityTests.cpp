#include <Ant/Math/Quaternion.h>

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
