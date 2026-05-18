#include <Ant/Math/GeometryQueries.h>

#include <catch_amalgamated.hpp>

TEST_CASE("GeometryQueries find closest points and point distances on segments", "[Math][GeometryQueries]")
{
    const Ant::Math::Vector3 start(0.0f, 0.0f, 0.0f);
    const Ant::Math::Vector3 end(10.0f, 0.0f, 0.0f);
    const Ant::Math::Vector3 point(4.0f, 3.0f, 0.0f);

    CHECK(Ant::Math::ClosestPointOnSegment(point, start, end).IsNearlyEqual(Ant::Math::Vector3(4.0f, 0.0f, 0.0f)));
    CHECK(Ant::Math::ClosestPointOnSegment(Ant::Math::Vector3(-5.0f, 1.0f, 0.0f), start, end).IsNearlyEqual(start));
    CHECK(Ant::Math::ClosestPointOnSegment(Ant::Math::Vector3(15.0f, 1.0f, 0.0f), start, end).IsNearlyEqual(end));
    CHECK(Ant::Math::PointDistToSegmentSquared(point, start, end) == Catch::Approx(9.0f));
    CHECK(Ant::Math::PointDistToSegment(point, start, end) == Catch::Approx(3.0f));
}

TEST_CASE("GeometryQueries intersect line segments with planes", "[Math][GeometryQueries]")
{
    const Ant::Math::Plane plane(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), -5.0f);
    const Ant::Math::Vector3 start(0.0f, 0.0f, 1.0f);
    const Ant::Math::Vector3 end(0.0f, 0.0f, 9.0f);

    Ant::Math::Vector3 intersection;
    CHECK(Ant::Math::GetTForSegmentPlaneIntersect(start, end, plane) == Catch::Approx(0.5f));
    CHECK(Ant::Math::SegmentPlaneIntersection(start, end, plane, intersection));
    CHECK(intersection.IsNearlyEqual(Ant::Math::Vector3(0.0f, 0.0f, 5.0f)));
    CHECK(Ant::Math::LinePlaneIntersection(start, end, plane).IsNearlyEqual(Ant::Math::Vector3(0.0f, 0.0f, 5.0f)));
    CHECK_FALSE(Ant::Math::SegmentPlaneIntersection(
        Ant::Math::Vector3(0.0f, 0.0f, 6.0f),
        Ant::Math::Vector3(0.0f, 0.0f, 9.0f),
        plane,
        intersection));
}

TEST_CASE("GeometryQueries intersect spheres and line segments with boxes", "[Math][GeometryQueries]")
{
    const Ant::Math::Box box(Ant::Math::Vector3(-1.0f, -1.0f, -1.0f), Ant::Math::Vector3(1.0f, 1.0f, 1.0f));

    CHECK(Ant::Math::SphereAABBIntersection(Ant::Math::Sphere(Ant::Math::Vector3(2.0f, 0.0f, 0.0f), 1.1f), box));
    CHECK_FALSE(Ant::Math::SphereAABBIntersection(Ant::Math::Sphere(Ant::Math::Vector3(3.0f, 0.0f, 0.0f), 1.0f), box));
    CHECK(Ant::Math::LineBoxIntersection(
        box,
        Ant::Math::Vector3(-2.0f, 0.0f, 0.0f),
        Ant::Math::Vector3(2.0f, 0.0f, 0.0f)));
    CHECK_FALSE(Ant::Math::LineBoxIntersection(
        box,
        Ant::Math::Vector3(-2.0f, 2.0f, 0.0f),
        Ant::Math::Vector3(2.0f, 2.0f, 0.0f)));
}

TEST_CASE("GeometryQueries intersect line segments with triangles", "[Math][GeometryQueries]")
{
    const Ant::Math::Vector3 a(0.0f, 0.0f, 0.0f);
    const Ant::Math::Vector3 b(4.0f, 0.0f, 0.0f);
    const Ant::Math::Vector3 c(0.0f, 4.0f, 0.0f);

    Ant::Math::Vector3 intersection;
    Ant::Math::Vector3 normal;
    CHECK(Ant::Math::SegmentTriangleIntersection(
        Ant::Math::Vector3(1.0f, 1.0f, 2.0f),
        Ant::Math::Vector3(1.0f, 1.0f, -2.0f),
        a,
        b,
        c,
        intersection,
        normal));
    CHECK(intersection.IsNearlyEqual(Ant::Math::Vector3(1.0f, 1.0f, 0.0f)));
    CHECK(normal.IsNearlyEqual(Ant::Math::Vector3(0.0f, 0.0f, 1.0f)));

    CHECK_FALSE(Ant::Math::SegmentTriangleIntersection(
        Ant::Math::Vector3(5.0f, 5.0f, 2.0f),
        Ant::Math::Vector3(5.0f, 5.0f, -2.0f),
        a,
        b,
        c,
        intersection,
        normal));
}
