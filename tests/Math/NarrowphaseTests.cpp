#include "Collision/Narrowphase.h"

#include <catch_amalgamated.hpp>

TEST_CASE("Narrowphase reports sphere and box overlap contacts", "[Math][Narrowphase]")
{
    const Ant::Math::TCollisionContact<float> sphereContact = Ant::Math::Narrowphase::OverlapSpheres(
        Ant::Math::Spheref(Ant::Math::Vector3f(0.0f, 0.0f, 0.0f), 2.0f),
        Ant::Math::Spheref(Ant::Math::Vector3f(3.0f, 0.0f, 0.0f), 2.0f));
    CHECK(sphereContact.Hit);
    CHECK(sphereContact.PenetrationDepth == Catch::Approx(1.0f));
    CHECK(sphereContact.Normal.IsNearlyEqual(Ant::Math::Vector3f::UnitX()));

    const Ant::Math::TCollisionContact<float> boxContact = Ant::Math::Narrowphase::OverlapAABBs(
        Ant::Math::Boxf(Ant::Math::Vector3f(0.0f, 0.0f, 0.0f), Ant::Math::Vector3f(2.0f, 2.0f, 2.0f)),
        Ant::Math::Boxf(Ant::Math::Vector3f(1.5f, 0.5f, 0.5f), Ant::Math::Vector3f(3.0f, 1.5f, 1.5f)));
    CHECK(boxContact.Hit);
    CHECK(boxContact.PenetrationDepth == Catch::Approx(0.5f));
    CHECK(boxContact.Normal.IsNearlyEqual(Ant::Math::Vector3f::UnitX()));

    CHECK_FALSE(Ant::Math::Narrowphase::OverlapSpheres(
                    Ant::Math::Spheref(Ant::Math::Vector3f(0.0f, 0.0f, 0.0f), 1.0f),
                    Ant::Math::Spheref(Ant::Math::Vector3f(3.0f, 0.0f, 0.0f), 1.0f))
                    .Hit);
}
