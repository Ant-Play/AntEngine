#include "CompGeom/ConvexHull2D.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <vector>

TEST_CASE("Signed polygon area retains precision far from the origin", "[Math][ConvexHull2D][LWC]")
{
    using namespace Ant::Math;
    constexpr WorldReal offset = 1.0e12;
    std::vector<Vector2> rectangle{{offset, offset}, {offset + 3, offset}, {offset + 3, offset + 4}, {offset, offset + 4}};
    CHECK(ComputeSignedArea2D(rectangle) == 12.0);
    std::reverse(rectangle.begin(), rectangle.end());
    CHECK(ComputeSignedArea2D(rectangle) == -12.0);
    CHECK(Cross2D(Vector2(0, 0), Vector2(1.0e20, 0), Vector2(0, 1.0e20)) == Catch::Approx(1.0e40));
}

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
