#include <Ant/Math/Math.h>

#include <catch_amalgamated.hpp>

#include <type_traits>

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
    float expressionValue = 0.0f;
    const Ant::Math::UInt128 wideUnsigned = Ant::Math::UInt128::FromParts(1u, 0u);
    const Ant::Math::BigInt bigInteger = Ant::Math::BigInt::FromString("12345678901234567890");
    const Ant::Math::DoubleFloat precise = Ant::Math::DoubleFloat::FromDouble(1.0e16) + Ant::Math::DoubleFloat::FromDouble(1.0);
    const Ant::Math::Vector3f pointf(1.0f, 2.0f, 3.0f);
    const Ant::Math::TranslationTransform3 translationTransform(pointf);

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
    CHECK(dualQuat.TransformPoint(pointf).IsNearlyEqual(pointf));
    CHECK(shBasis[0] == Catch::Approx(0.2820947918f));
    CHECK(Ant::Math::SolveQuadratic(1.0f, -3.0f, 2.0f).size() == 2u);
    CHECK(Ant::Math::EvaluateMathExpression("1 + 2 * 3", expressionValue));
    CHECK(expressionValue == Catch::Approx(7.0f));
    CHECK(wideUnsigned.ToString() == "18446744073709551616");
    CHECK(bigInteger.ToString() == "12345678901234567890");
    CHECK(precise.Low() == Catch::Approx(1.0));
    CHECK(translationTransform.TransformPoint(pointf).IsNearlyEqual(Ant::Math::Vector3f(2.0f, 4.0f, 6.0f)));
    CHECK(Ant::Math::ConvertDistance(1.0f, Ant::Math::DistanceUnit::Meters, Ant::Math::DistanceUnit::Centimeters) == Catch::Approx(100.0f));
}

TEST_CASE("Math umbrella header exposes precision bridge surface", "[Math][Header]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector3, Ant::Math::Vector3d>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector3f, Ant::Math::TVector3<Ant::Math::RenderReal>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Vector3d, Ant::Math::TVector3<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Matrix4x4d, Ant::Math::TMatrix4x4<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Quaterniond, Ant::Math::TQuat<double>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Transform3d, Ant::Math::TTransform<double>>);

    const Ant::Math::Vector3d widened = Ant::Math::ToVector3d(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f));
    CHECK(widened.Z() == Catch::Approx(3.0));
    CHECK(Ant::Math::RealNearlyEqual(1.0, 1.0 + (Ant::Math::DoubleKindaSmallNumber * 0.5)));
}
