#include "CompGeom/ConvexHull2D.h"

#include <catch_amalgamated.hpp>

#include <vector>

TEST_CASE("ConvexHull2D removes duplicate and interior points", "[Math][ConvexHull2D]")
{
    const std::vector<Ant::Math::Vector2> points = {
        Ant::Math::Vector2(0.0f, 0.0f),
        Ant::Math::Vector2(1.0f, 0.0f),
        Ant::Math::Vector2(1.0f, 1.0f),
        Ant::Math::Vector2(0.0f, 1.0f),
        Ant::Math::Vector2(0.5f, 0.5f),
        Ant::Math::Vector2(1.0f, 1.0f)
    };

    const std::vector<Ant::Math::Vector2> hull = Ant::Math::ComputeConvexHull2D(points);
    REQUIRE(hull.size() == 4u);
    CHECK(hull[0].IsNearlyEqual(Ant::Math::Vector2(0.0f, 0.0f)));
    CHECK(hull[1].IsNearlyEqual(Ant::Math::Vector2(1.0f, 0.0f)));
    CHECK(hull[2].IsNearlyEqual(Ant::Math::Vector2(1.0f, 1.0f)));
    CHECK(hull[3].IsNearlyEqual(Ant::Math::Vector2(0.0f, 1.0f)));
    CHECK(Ant::Math::ComputeSignedArea2D(hull) > 0.0f);
}

TEST_CASE("ConvexHull2D reduces collinear points to endpoints", "[Math][ConvexHull2D]")
{
    const std::vector<Ant::Math::Vector2> points = {
        Ant::Math::Vector2(0.0f, 0.0f),
        Ant::Math::Vector2(1.0f, 0.0f),
        Ant::Math::Vector2(2.0f, 0.0f),
        Ant::Math::Vector2(3.0f, 0.0f)
    };

    const std::vector<Ant::Math::Vector2> hull = Ant::Math::ComputeConvexHull2D(points);
    REQUIRE(hull.size() == 2u);
    CHECK(hull[0].IsNearlyEqual(Ant::Math::Vector2(0.0f, 0.0f)));
    CHECK(hull[1].IsNearlyEqual(Ant::Math::Vector2(3.0f, 0.0f)));
}
