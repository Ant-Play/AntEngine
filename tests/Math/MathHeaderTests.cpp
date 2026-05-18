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

    CHECK(identityMatrix.TransformPoint(point).IsNearlyEqual(point));
    CHECK(identityRotation.RotateVector(point).IsNearlyEqual(point));
    CHECK(identityTransform.TransformPoint(point).IsNearlyEqual(point));
    CHECK(white.A() == 255);
    CHECK(half.Bits() == 0x3c00);
    CHECK(stream.NextFloat() >= 0.0f);
    CHECK(range.Contains(0.5f));
    CHECK(Ant::Math::ConvertDistance(1.0f, Ant::Math::DistanceUnit::Meters, Ant::Math::DistanceUnit::Centimeters) == Catch::Approx(100.0f));
}
