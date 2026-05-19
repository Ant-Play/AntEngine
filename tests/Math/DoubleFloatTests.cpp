#include <Ant/Math/DoubleFloat.h>

#include <catch_amalgamated.hpp>

namespace
{
    void CheckVector3d(const Ant::Math::Vector3d& value, double x, double y, double z)
    {
        CHECK(value.X() == Catch::Approx(x));
        CHECK(value.Y() == Catch::Approx(y));
        CHECK(value.Z() == Catch::Approx(z));
    }

    void CheckVector3f(const Ant::Math::Vector3f& value, float x, float y, float z)
    {
        CHECK(value.X() == Catch::Approx(x));
        CHECK(value.Y() == Catch::Approx(y));
        CHECK(value.Z() == Catch::Approx(z));
    }
}

TEST_CASE("DoubleFloat preserves a low component when adding a small value to a huge value", "[Math][DoubleFloat]")
{
    const Ant::Math::DoubleFloat huge = Ant::Math::DoubleFloat::FromDouble(1.0e16);
    const Ant::Math::DoubleFloat small = Ant::Math::DoubleFloat::FromDouble(1.0);

    const Ant::Math::DoubleFloat sum = huge + small;

    CHECK(sum.High() == Catch::Approx(1.0e16));
    CHECK(sum.Low() == Catch::Approx(1.0));
    CHECK(sum.ToDouble() == Catch::Approx(1.0e16));
}

TEST_CASE("DoubleFloat subtraction roundtrips precision stored in the low component", "[Math][DoubleFloat]")
{
    const Ant::Math::DoubleFloat huge = Ant::Math::DoubleFloat::FromDouble(1.0e16);
    const Ant::Math::DoubleFloat small = Ant::Math::DoubleFloat::FromDouble(3.0);
    const Ant::Math::DoubleFloat sum = huge + small;

    const Ant::Math::DoubleFloat difference = sum - huge;

    CHECK(difference.High() == Catch::Approx(3.0));
    CHECK(difference.Low() == Catch::Approx(0.0).margin(1.0e-12));
    CHECK(difference.IsNearlyEqual(small, 1.0e-12));
}

TEST_CASE("DoubleFloat multiplication keeps compensated product error", "[Math][DoubleFloat]")
{
    const Ant::Math::DoubleFloat a = Ant::Math::DoubleFloat::FromDouble(1.0e16) + Ant::Math::DoubleFloat::FromDouble(1.0);
    const Ant::Math::DoubleFloat b = Ant::Math::DoubleFloat::FromDouble(2.0);

    const Ant::Math::DoubleFloat product = a * b;

    CHECK(product.High() == Catch::Approx(2.0e16));
    CHECK(product.Low() == Catch::Approx(2.0));
    CHECK((product - Ant::Math::DoubleFloat::FromDouble(2.0e16)).High() == Catch::Approx(2.0));
}

TEST_CASE("DoubleFloatVector3 computes offsets from large origins using split precision", "[Math][DoubleFloat]")
{
    const Ant::Math::DoubleFloatVector3 origin(
        Ant::Math::DoubleFloat::FromDouble(1.0e16),
        Ant::Math::DoubleFloat::FromDouble(-1.0e16),
        Ant::Math::DoubleFloat::FromDouble(1.0e16));
    const Ant::Math::DoubleFloatVector3 position = origin + Ant::Math::DoubleFloatVector3::FromVector3d(Ant::Math::Vector3d(12.5, -4.25, 0.5));

    const Ant::Math::Vector3d offset = position.OffsetFrom(origin);

    CheckVector3d(offset, 12.5, -4.25, 0.5);
    CheckVector3f(position.OffsetFromRender(origin), 12.5f, -4.25f, 0.5f);
}

TEST_CASE("DoubleFloatVector3 exposes explicit world and render conversions", "[Math][DoubleFloat]")
{
    const Ant::Math::Vector3d world(100000000.25, -50000000.5, 0.125);
    const Ant::Math::DoubleFloatVector3 precise = Ant::Math::DoubleFloatVector3::FromVector3d(world);

    CheckVector3d(precise.ToVector3d(), 100000000.25, -50000000.5, 0.125);
    CheckVector3f(precise.ToVector3f(), 100000000.0f, -50000000.0f, 0.125f);
}

TEST_CASE("DoubleFloat accumulates repeated tiny offsets around a huge value", "[Math][DoubleFloat]")
{
    Ant::Math::DoubleFloat value = Ant::Math::DoubleFloat::FromDouble(1.0e16);
    for (int index = 0; index < 8; ++index)
    {
        value = value + Ant::Math::DoubleFloat::FromDouble(0.25);
    }

    const Ant::Math::DoubleFloat offset = value - Ant::Math::DoubleFloat::FromDouble(1.0e16);

    CHECK(offset.High() == Catch::Approx(2.0));
    CHECK(offset.Low() == Catch::Approx(0.0).margin(1.0e-12));
}

TEST_CASE("DoubleFloat IsNearlyEqual compares combined high and low values", "[Math][DoubleFloat]")
{
    const Ant::Math::DoubleFloat a(10.0, 0.25);
    const Ant::Math::DoubleFloat near(10.0, 0.250001);
    const Ant::Math::DoubleFloat far(10.0, 0.5);

    CHECK(a.Normalized().IsNearlyEqual(Ant::Math::DoubleFloat(10.25, 0.0), 1.0e-12));
    CHECK(a.IsNearlyEqual(near, 1.0e-5));
    CHECK_FALSE(a.IsNearlyEqual(far, 1.0e-5));
}
