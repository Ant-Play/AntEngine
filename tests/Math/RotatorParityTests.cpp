#include "Math/Quaternion.h"

#include <catch_amalgamated.hpp>

#include <limits>

TEST_CASE("Rotator parity covers normalization aliases and equality", "[Math][RotatorParity]")
{
    const Ant::Math::Rotator normalized = Ant::Math::Rotator(181.0, -181.0, 360.0).GetNormalized();
    CHECK(normalized.Pitch() == Catch::Approx(-179.0));
    CHECK(normalized.Yaw() == Catch::Approx(179.0));
    CHECK(normalized.Roll() == Catch::Approx(0.0));

    const Ant::Math::Rotator denormalized = Ant::Math::Rotator(-1.0, 361.0, 720.0).GetDenormalized();
    CHECK(denormalized.Pitch() == Catch::Approx(359.0));
    CHECK(denormalized.Yaw() == Catch::Approx(1.0));
    CHECK(denormalized.Roll() == Catch::Approx(0.0));

    Ant::Math::Rotator mutating(0.0, 540.0, -540.0);
    mutating.Normalize();
    CHECK(mutating.Yaw() == Catch::Approx(180.0));
    CHECK(mutating.Roll() == Catch::Approx(180.0));

    CHECK(Ant::Math::Rotator(0.0, 360.0, 0.0).Equals(Ant::Math::Rotator::Zero()));
    CHECK(Ant::Math::Rotator(0.0, 45.0, 0.0).EqualsOrientation(Ant::Math::Rotator(0.0, 405.0, 0.0)));
}

TEST_CASE("Rotator parity covers vector, quat, euler and closest representation", "[Math][RotatorParity]")
{
    const Ant::Math::Rotator yaw90(0.0, 90.0, 0.0);
    CHECK(yaw90.Vector().IsNearlyEqual(Ant::Math::Vector3(0.0, 1.0, 0.0), 0.000001));

    const Ant::Math::Vector3 rotated = yaw90.RotateVector(Ant::Math::Vector3(1.0, 0.0, 0.0));
    CHECK(rotated.IsNearlyEqual(Ant::Math::Vector3(0.0, 1.0, 0.0), 0.000001));
    CHECK(yaw90.UnrotateVector(rotated).IsNearlyEqual(Ant::Math::Vector3(1.0, 0.0, 0.0), 0.000001));
    CHECK(yaw90.Inverse().RotateVector(rotated).IsNearlyEqual(Ant::Math::Vector3(1.0, 0.0, 0.0), 0.000001));

    const Ant::Math::Quaternion quat = yaw90.Quaternion();
    CHECK(quat.RotateVector(Ant::Math::Vector3(1.0, 0.0, 0.0)).IsNearlyEqual(Ant::Math::Vector3(0.0, 1.0, 0.0), 0.000001));

    CHECK(Ant::Math::Rotator(10.0, 20.0, 30.0).Euler().IsNearlyEqual(Ant::Math::Vector3(30.0, 10.0, 20.0)));
    CHECK(Ant::Math::Rotator::MakeFromEuler(Ant::Math::Vector3(30.0, 10.0, 20.0)).Equals(Ant::Math::Rotator(10.0, 20.0, 30.0)));

    CHECK(Ant::Math::Rotator(std::numeric_limits<double>::quiet_NaN(), 0.0, 0.0).ContainsNaN());

    Ant::Math::Rotator candidate(0.0, 10.0, 0.0);
    Ant::Math::Rotator(0.0, 350.0, 0.0).SetClosestToMe(candidate);
    CHECK(candidate.Yaw() == Catch::Approx(370.0));
}
