#include <Ant/Math/Random.h>

#include <catch_amalgamated.hpp>

#include <cmath>

TEST_CASE("RandomStream exposes UE-style random scalar aliases", "[Math][Random]")
{
    Ant::Math::RandomStream stream(1234);

    const float fraction = stream.FRand();
    CHECK(fraction >= 0.0f);
    CHECK(fraction < 1.0f);

    const int helper = stream.RandHelper(8);
    CHECK(helper >= 0);
    CHECK(helper < 8);

    const int integer = stream.RandRange(-5, 5);
    CHECK(integer >= -5);
    CHECK(integer <= 5);

    const double real = stream.FRandRange(-2.0, 3.0);
    CHECK(real >= -2.0);
    CHECK(real < 3.0);

    Ant::Math::RandomStream boolA(42);
    Ant::Math::RandomStream boolB(42);
    CHECK(boolA.RandBool() == boolB.RandBool());
}

TEST_CASE("RandomStream samples deterministic unit vectors", "[Math][Random]")
{
    Ant::Math::RandomStream a(77);
    Ant::Math::RandomStream b(77);

    const Ant::Math::Vector3 first = a.GetUnitVector();
    const Ant::Math::Vector3 second = b.VRand();

    CHECK(first.IsNearlyEqual(second));
    CHECK(first.Length() == Catch::Approx(1.0).epsilon(0.000001));
}

TEST_CASE("RandomStream samples vectors inside circular cones", "[Math][Random]")
{
    Ant::Math::RandomStream stream(99);
    const Ant::Math::Vector3 direction(0.0, 0.0, 1.0);

    const Ant::Math::Vector3 cone = stream.VRandCone(direction, Ant::Math::ToRadians(10.0f));
    CHECK(cone.Length() == Catch::Approx(1.0).epsilon(0.000001));
    CHECK(cone.Dot(direction) >= std::cos(Ant::Math::ToRadians(10.0f)) - 0.000001);

    const Ant::Math::Vector3 squishedCone = stream.VRandCone(direction, Ant::Math::ToRadians(20.0f), Ant::Math::ToRadians(5.0f));
    CHECK(squishedCone.Length() == Catch::Approx(1.0).epsilon(0.000001));
    CHECK(squishedCone.Dot(direction) >= std::cos(Ant::Math::ToRadians(20.0f)) - 0.000001);
}

TEST_CASE("RandomStream samples points in circle and box", "[Math][Random]")
{
    Ant::Math::RandomStream stream(2026);

    const Ant::Math::Vector2 point = stream.RandPointInCircle(4.0);
    CHECK(point.Length() <= 4.0);

    const Ant::Math::Box box(
        Ant::Math::Vector3(-1.0, 2.0, 5.0),
        Ant::Math::Vector3(3.0, 4.0, 6.0));
    const Ant::Math::Vector3 boxPoint = stream.RandPointInBox(box);
    CHECK(boxPoint.X() >= -1.0);
    CHECK(boxPoint.X() < 3.0);
    CHECK(boxPoint.Y() >= 2.0);
    CHECK(boxPoint.Y() < 4.0);
    CHECK(boxPoint.Z() >= 5.0);
    CHECK(boxPoint.Z() < 6.0);
}
