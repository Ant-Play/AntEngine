#include <Ant/Math/MathInterpolation.h>
#include <Ant/Math/Matrix.h>
#include <Ant/Math/Quaternion.h>
#include <Ant/Math/Rotator.h>

#include <catch_amalgamated.hpp>

TEST_CASE("Rotator deep parity snaps winds and adds raw angles", "[Math][Rotator][DeepParity]")
{
    const Ant::Math::Rotator snapped = Ant::Math::Rotator(13.0, 27.0, -44.0).GridSnap(Ant::Math::Rotator(10.0, 15.0, 20.0));
    CHECK(snapped.IsNearlyEqual(Ant::Math::Rotator(10.0, 30.0, -40.0)));

    Ant::Math::Rotator winding;
    Ant::Math::Rotator remainder;
    Ant::Math::Rotator(725.0, -450.0, 181.0).GetWindingAndRemainder(winding, remainder);
    CHECK(remainder.IsNearlyEqual(Ant::Math::Rotator(5.0, -90.0, -179.0)));
    CHECK(winding.IsNearlyEqual(Ant::Math::Rotator(720.0, -360.0, 360.0)));

    CHECK(Ant::Math::Rotator(1.0, 2.0, 3.0).Add(10.0, 20.0, 30.0).IsNearlyEqual(Ant::Math::Rotator(11.0, 22.0, 33.0)));
    CHECK(Ant::Math::Rotator(360.0, -720.0, 0.0).IsZero());
    CHECK_FALSE(Ant::Math::Rotator(0.0, 1.0, 0.0).IsZero());
}

TEST_CASE("Rotator deep parity exposes orientation inverse", "[Math][Rotator][DeepParity]")
{
    const Ant::Math::Rotator rotator(10.0, 20.0, 30.0);
    const Ant::Math::Vector3 sample(2.0, -1.0, 3.0);
    const Ant::Math::Vector3 rotated = rotator.RotateVector(sample);
    CHECK(rotator.GetInverse().RotateVector(rotated).IsNearlyEqual(sample, 1.0e-8));
}

TEST_CASE("Rotator deep parity maps matrix axes to UE-style components", "[Math][Rotator][DeepParity]")
{
    Ant::Math::Rotator rotator(10.0, 20.0, 30.0);
    CHECK(rotator.GetComponentForAxis(Ant::Math::MatrixAxis::X) == Catch::Approx(30.0));
    CHECK(rotator.GetComponentForAxis(Ant::Math::MatrixAxis::Y) == Catch::Approx(10.0));
    CHECK(rotator.GetComponentForAxis(Ant::Math::MatrixAxis::Z) == Catch::Approx(20.0));
    CHECK(rotator.GetComponentForAxis(Ant::Math::MatrixAxis::None) == Catch::Approx(0.0));

    rotator.SetComponentForAxis(Ant::Math::MatrixAxis::X, 40.0);
    rotator.SetComponentForAxis(Ant::Math::MatrixAxis::Y, 50.0);
    rotator.SetComponentForAxis(Ant::Math::MatrixAxis::Z, 60.0);
    CHECK(rotator.IsNearlyEqual(Ant::Math::Rotator(50.0, 60.0, 40.0)));
}

TEST_CASE("Rotator deep parity compresses axes and lerps ranges without shortest path", "[Math][Rotator][DeepParity]")
{
    CHECK(Ant::Math::Rotator::CompressAxisToByte(90.0) == 64);
    CHECK(Ant::Math::Rotator::DecompressAxisFromByte(64) == Catch::Approx(90.0));
    CHECK(Ant::Math::Rotator::CompressAxisToShort(180.0) == 32768);
    CHECK(Ant::Math::Rotator::DecompressAxisFromShort(32768) == Catch::Approx(180.0));

    const Ant::Math::Rotator ranged = Ant::Math::LerpRange(
        Ant::Math::Rotator(0.0, 350.0, 0.0),
        Ant::Math::Rotator(0.0, 10.0, 0.0),
        0.5);
    CHECK(ranged.IsNearlyEqual(Ant::Math::Rotator(0.0, 180.0, 0.0)));
}
