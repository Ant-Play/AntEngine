#include <Ant/Math/Vector.h>

#include <catch_amalgamated.hpp>

TEST_CASE("Vector2 supports addition and dot product", "[Math][Vector2]")
{
    const Ant::Math::Vector2 a(1.0f, 2.0f);
    const Ant::Math::Vector2 b(3.0f, 4.0f);

    const Ant::Math::Vector2 sum = a + b;

    CHECK(sum.X() == Catch::Approx(4.0f));
    CHECK(sum.Y() == Catch::Approx(6.0f));
    CHECK(a.Dot(b) == Catch::Approx(11.0f));
}

TEST_CASE("Vector2 supports expanded arithmetic and normalization", "[Math][Vector2]")
{
    const Ant::Math::Vector2 a(3.0f, 4.0f);
    const Ant::Math::Vector2 b(1.0f, -2.0f);

    const Ant::Math::Vector2 difference = a - b;
    const Ant::Math::Vector2 scaled = a * 2.0f;
    const Ant::Math::Vector2 divided = a / 2.0f;
    const Ant::Math::Vector2 negated = -b;
    const Ant::Math::Vector2 normalized = a.Normalized();
    const Ant::Math::Vector2 zero = Ant::Math::Vector2::Zero();
    const Ant::Math::Vector2 normalizedZero = zero.Normalized();

    CHECK(difference.X() == Catch::Approx(2.0f));
    CHECK(difference.Y() == Catch::Approx(6.0f));
    CHECK(scaled.X() == Catch::Approx(6.0f));
    CHECK(scaled.Y() == Catch::Approx(8.0f));
    CHECK(divided.X() == Catch::Approx(1.5f));
    CHECK(divided.Y() == Catch::Approx(2.0f));
    CHECK(negated.X() == Catch::Approx(-1.0f));
    CHECK(negated.Y() == Catch::Approx(2.0f));
    CHECK(a.LengthSquared() == Catch::Approx(25.0f));
    CHECK(a.Length() == Catch::Approx(5.0f));
    CHECK(normalized.X() == Catch::Approx(0.6f));
    CHECK(normalized.Y() == Catch::Approx(0.8f));
    CHECK(normalizedZero.X() == Catch::Approx(0.0f));
    CHECK(normalizedZero.Y() == Catch::Approx(0.0f));
    CHECK(a.DistanceTo(b) == Catch::Approx(6.324555f));
    CHECK(zero.IsNearlyZero());
    CHECK(Ant::Math::Vector2(0.000000001, -0.000000002).IsNearlyZero());
    CHECK(a.IsNearlyEqual(Ant::Math::Vector2(3.000000001, 3.999999999)));
    CHECK_FALSE(a.IsNearlyEqual(b));
    CHECK(zero.X() == Catch::Approx(0.0f));
    CHECK(zero.Y() == Catch::Approx(0.0f));
}

TEST_CASE("Vector3 supports addition and dot product", "[Math][Vector3]")
{
    const Ant::Math::Vector3 a(1.0f, 2.0f, 3.0f);
    const Ant::Math::Vector3 b(4.0f, 5.0f, 6.0f);

    const Ant::Math::Vector3 sum = a + b;

    CHECK(sum.X() == Catch::Approx(5.0f));
    CHECK(sum.Y() == Catch::Approx(7.0f));
    CHECK(sum.Z() == Catch::Approx(9.0f));
    CHECK(a.Dot(b) == Catch::Approx(32.0f));
}

TEST_CASE("Vector3 supports expanded arithmetic, cross product, and normalization", "[Math][Vector3]")
{
    const Ant::Math::Vector3 a(2.0f, -3.0f, 6.0f);
    const Ant::Math::Vector3 b(-1.0f, 5.0f, 2.0f);

    const Ant::Math::Vector3 difference = a - b;
    const Ant::Math::Vector3 scaled = a * 0.5f;
    const Ant::Math::Vector3 divided = a / 2.0f;
    const Ant::Math::Vector3 negated = -b;
    const Ant::Math::Vector3 normalized = a.Normalized();
    const Ant::Math::Vector3 cross = Ant::Math::Vector3(1.0f, 0.0f, 0.0f).Cross(Ant::Math::Vector3(0.0f, 1.0f, 0.0f));
    const Ant::Math::Vector3 zero = Ant::Math::Vector3::Zero();
    const Ant::Math::Vector3 normalizedZero = zero.Normalized();

    CHECK(difference.X() == Catch::Approx(3.0f));
    CHECK(difference.Y() == Catch::Approx(-8.0f));
    CHECK(difference.Z() == Catch::Approx(4.0f));
    CHECK(scaled.X() == Catch::Approx(1.0f));
    CHECK(scaled.Y() == Catch::Approx(-1.5f));
    CHECK(scaled.Z() == Catch::Approx(3.0f));
    CHECK(divided.X() == Catch::Approx(1.0f));
    CHECK(divided.Y() == Catch::Approx(-1.5f));
    CHECK(divided.Z() == Catch::Approx(3.0f));
    CHECK(negated.X() == Catch::Approx(1.0f));
    CHECK(negated.Y() == Catch::Approx(-5.0f));
    CHECK(negated.Z() == Catch::Approx(-2.0f));
    CHECK(a.LengthSquared() == Catch::Approx(49.0f));
    CHECK(a.Length() == Catch::Approx(7.0f));
    CHECK(normalized.X() == Catch::Approx(2.0f / 7.0f));
    CHECK(normalized.Y() == Catch::Approx(-3.0f / 7.0f));
    CHECK(normalized.Z() == Catch::Approx(6.0f / 7.0f));
    CHECK(normalizedZero.X() == Catch::Approx(0.0f));
    CHECK(normalizedZero.Y() == Catch::Approx(0.0f));
    CHECK(normalizedZero.Z() == Catch::Approx(0.0f));
    CHECK(cross.X() == Catch::Approx(0.0f));
    CHECK(cross.Y() == Catch::Approx(0.0f));
    CHECK(cross.Z() == Catch::Approx(1.0f));
    CHECK(a.DistanceTo(b) == Catch::Approx(9.433981f));
    CHECK(zero.IsNearlyZero());
    CHECK(Ant::Math::Vector3(0.000000001, -0.000000002, 0.000000003).IsNearlyZero());
    CHECK(a.IsNearlyEqual(Ant::Math::Vector3(2.000000001, -3.000000001, 5.999999999)));
    CHECK_FALSE(a.IsNearlyEqual(b));
    CHECK(zero.X() == Catch::Approx(0.0f));
    CHECK(zero.Y() == Catch::Approx(0.0f));
    CHECK(zero.Z() == Catch::Approx(0.0f));
}

TEST_CASE("Vector4 supports addition and dot product", "[Math][Vector4]")
{
    const Ant::Math::Vector4 a(1.0f, 2.0f, 3.0f, 4.0f);
    const Ant::Math::Vector4 b(5.0f, 6.0f, 7.0f, 8.0f);

    const Ant::Math::Vector4 sum = a + b;

    CHECK(sum.X() == Catch::Approx(6.0f));
    CHECK(sum.Y() == Catch::Approx(8.0f));
    CHECK(sum.Z() == Catch::Approx(10.0f));
    CHECK(sum.W() == Catch::Approx(12.0f));
    CHECK(a.Dot(b) == Catch::Approx(70.0f));
}

TEST_CASE("Vector4 supports expanded arithmetic and normalization", "[Math][Vector4]")
{
    const Ant::Math::Vector4 a(1.0f, 2.0f, 2.0f, 4.0f);
    const Ant::Math::Vector4 b(-3.0f, 5.0f, 1.0f, -2.0f);

    const Ant::Math::Vector4 difference = a - b;
    const Ant::Math::Vector4 scaled = a * 3.0f;
    const Ant::Math::Vector4 divided = a / 2.0f;
    const Ant::Math::Vector4 negated = -b;
    const Ant::Math::Vector4 normalized = a.Normalized();
    const Ant::Math::Vector4 zero = Ant::Math::Vector4::Zero();
    const Ant::Math::Vector4 normalizedZero = zero.Normalized();

    CHECK(difference.X() == Catch::Approx(4.0f));
    CHECK(difference.Y() == Catch::Approx(-3.0f));
    CHECK(difference.Z() == Catch::Approx(1.0f));
    CHECK(difference.W() == Catch::Approx(6.0f));
    CHECK(scaled.X() == Catch::Approx(3.0f));
    CHECK(scaled.Y() == Catch::Approx(6.0f));
    CHECK(scaled.Z() == Catch::Approx(6.0f));
    CHECK(scaled.W() == Catch::Approx(12.0f));
    CHECK(divided.X() == Catch::Approx(0.5f));
    CHECK(divided.Y() == Catch::Approx(1.0f));
    CHECK(divided.Z() == Catch::Approx(1.0f));
    CHECK(divided.W() == Catch::Approx(2.0f));
    CHECK(negated.X() == Catch::Approx(3.0f));
    CHECK(negated.Y() == Catch::Approx(-5.0f));
    CHECK(negated.Z() == Catch::Approx(-1.0f));
    CHECK(negated.W() == Catch::Approx(2.0f));
    CHECK(a.LengthSquared() == Catch::Approx(25.0f));
    CHECK(a.Length() == Catch::Approx(5.0f));
    CHECK(normalized.X() == Catch::Approx(0.2f));
    CHECK(normalized.Y() == Catch::Approx(0.4f));
    CHECK(normalized.Z() == Catch::Approx(0.4f));
    CHECK(normalized.W() == Catch::Approx(0.8f));
    CHECK(normalizedZero.X() == Catch::Approx(0.0f));
    CHECK(normalizedZero.Y() == Catch::Approx(0.0f));
    CHECK(normalizedZero.Z() == Catch::Approx(0.0f));
    CHECK(normalizedZero.W() == Catch::Approx(0.0f));
    CHECK(a.DistanceTo(b) == Catch::Approx(7.874008f));
    CHECK(zero.IsNearlyZero());
    CHECK(Ant::Math::Vector4(0.000000001, -0.000000002, 0.000000003, -0.000000004).IsNearlyZero());
    CHECK(a.IsNearlyEqual(Ant::Math::Vector4(1.000000001, 2.000000001, 1.999999999, 3.999999999)));
    CHECK_FALSE(a.IsNearlyEqual(b));
    CHECK(zero.X() == Catch::Approx(0.0f));
    CHECK(zero.Y() == Catch::Approx(0.0f));
    CHECK(zero.Z() == Catch::Approx(0.0f));
    CHECK(zero.W() == Catch::Approx(0.0f));
}
