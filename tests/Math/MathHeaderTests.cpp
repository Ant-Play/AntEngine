#include <Ant/Math/Math.h>

#include <catch_amalgamated.hpp>

TEST_CASE("Math umbrella header exposes first version public types", "[Math][Header]")
{
    const Ant::Math::Vector3 point(1.0f, 2.0f, 3.0f);
    const Ant::Math::Matrix4x4 identityMatrix = Ant::Math::Matrix4x4::Identity();
    const Ant::Math::Quaternion identityRotation = Ant::Math::Quaternion::Identity();
    const Ant::Math::Transform identityTransform = Ant::Math::Transform::Identity();
    const Ant::Math::Color white = Ant::Math::Color::White();
    const Ant::Math::Float16 half(1.0f);
    Ant::Math::RandomStream stream(9);
    const Ant::Math::FloatRange range(0.0f, 1.0f);
    const Ant::Math::FloatInterval interval = Ant::Math::FloatInterval::Closed(0.0f, 1.0f);
    Ant::Math::FloatRangeSet rangeSet;
    const Ant::Math::GuardedInt<int> checkedValue(4);
    const Ant::Math::DualQuaternion dualQuat = Ant::Math::DualQuaternion::Identity();
    const Ant::Math::SH3Basis shBasis = Ant::Math::EvaluateSH3Basis(Ant::Math::Vector3(0.0f, 0.0f, 1.0f));

    CHECK(identityMatrix.TransformPoint(point).IsNearlyEqual(point));
    CHECK(identityRotation.RotateVector(point).IsNearlyEqual(point));
    CHECK(identityTransform.TransformPoint(point).IsNearlyEqual(point));
    CHECK(white.A() == 255);
    CHECK(half.Bits() == 0x3c00);
    CHECK(stream.NextFloat() >= 0.0f);
    CHECK(range.Contains(0.5f));
    CHECK(interval.Contains(0.5f));
    rangeSet.Add(interval);
    CHECK(rangeSet.Contains(0.5f));
    CHECK((checkedValue + Ant::Math::GuardedInt<int>(2)).ValueOr(0) == 6);
    CHECK(dualQuat.TransformPoint(point).IsNearlyEqual(point));
    CHECK(shBasis[0] == Catch::Approx(0.2820947918f));
    CHECK(Ant::Math::SolveQuadratic(1.0f, -3.0f, 2.0f).size() == 2u);
    CHECK(Ant::Math::ConvertDistance(1.0f, Ant::Math::DistanceUnit::Meters, Ant::Math::DistanceUnit::Centimeters) == Catch::Approx(100.0f));
}
