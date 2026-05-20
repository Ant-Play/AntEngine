#include "Intersection/GeometryQueries.h"

#include <catch_amalgamated.hpp>

#include <type_traits>

TEST_CASE("GeometryQueries exposes double defaults and explicit float results", "[Math][GeometryQueries]")
{
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RaycastHit, Ant::Math::TRaycastHit<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RaycastHitf, Ant::Math::TRaycastHit<float>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::RaycastHitd, Ant::Math::TRaycastHit<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::DistanceQueryResult, Ant::Math::TDistanceQueryResult<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::DistanceQueryResultf, Ant::Math::TDistanceQueryResult<float>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::DistanceQueryResultd, Ant::Math::TDistanceQueryResult<double>>);

    const Ant::Math::Vector3 start(0.0, 0.0, 0.0);
    const Ant::Math::Vector3 end(10.0, 0.0, 0.0);
    const Ant::Math::Vector3 point(4.0, 3.0, 0.0);

    const Ant::Math::Vector3 closest = Ant::Math::ClosestPointOnSegment(point, start, end);
    CHECK(closest.IsNearlyEqual(Ant::Math::Vector3(4.0, 0.0, 0.0)));
    CHECK(Ant::Math::PointDistToSegment(point, start, end) == Catch::Approx(3.0));

    const Ant::Math::RaycastHit hit = Ant::Math::RaycastPlane(
        Ant::Math::Ray(Ant::Math::Vector3(0.0, 0.0, 3.0), Ant::Math::Vector3(0.0, 0.0, -1.0)),
        Ant::Math::Plane(Ant::Math::Vector3(0.0, 0.0, 1.0), 0.0));
    CHECK(hit.Hit);
    CHECK(hit.Time == Catch::Approx(3.0));
    CHECK(hit.Point.IsNearlyEqual(Ant::Math::Vector3(0.0, 0.0, 0.0)));

    const Ant::Math::RaycastHitf hitf = Ant::Math::RaycastPlane(
        Ant::Math::Rayf(Ant::Math::Vector3f(0.0f, 0.0f, 3.0f), Ant::Math::Vector3f(0.0f, 0.0f, -1.0f)),
        Ant::Math::Planef(Ant::Math::Vector3f(0.0f, 0.0f, 1.0f), 0.0f));
    CHECK(hitf.Hit);
    CHECK(hitf.Time == Catch::Approx(3.0f));
    CHECK(hitf.Point.IsNearlyEqual(Ant::Math::Vector3f(0.0f, 0.0f, 0.0f)));
}

TEST_CASE("GeometryQueries find closest points and point distances on segments", "[Math][GeometryQueries]")
{
    const Ant::Math::Vector3f start(0.0f, 0.0f, 0.0f);
    const Ant::Math::Vector3f end(10.0f, 0.0f, 0.0f);
    const Ant::Math::Vector3f point(4.0f, 3.0f, 0.0f);

    CHECK(Ant::Math::ClosestPointOnSegment(point, start, end).IsNearlyEqual(Ant::Math::Vector3f(4.0f, 0.0f, 0.0f)));
    CHECK(Ant::Math::ClosestPointOnSegment(Ant::Math::Vector3f(-5.0f, 1.0f, 0.0f), start, end).IsNearlyEqual(start));
    CHECK(Ant::Math::ClosestPointOnSegment(Ant::Math::Vector3f(15.0f, 1.0f, 0.0f), start, end).IsNearlyEqual(end));
    CHECK(Ant::Math::PointDistToSegmentSquared(point, start, end) == Catch::Approx(9.0f));
    CHECK(Ant::Math::PointDistToSegment(point, start, end) == Catch::Approx(3.0f));
}

TEST_CASE("GeometryQueries find closest points and point distances on boxes", "[Math][GeometryQueries]")
{
    const Ant::Math::Boxf box(Ant::Math::Vector3f(-1.0f, -2.0f, -3.0f), Ant::Math::Vector3f(1.0f, 2.0f, 3.0f));

    CHECK(Ant::Math::ClosestPointOnBox(Ant::Math::Vector3f(4.0f, 0.0f, -5.0f), box).IsNearlyEqual(Ant::Math::Vector3f(1.0f, 0.0f, -3.0f)));
    CHECK(Ant::Math::PointDistToBoxSquared(Ant::Math::Vector3f(4.0f, 2.0f, 3.0f), box) == Catch::Approx(9.0f));
    CHECK(Ant::Math::PointDistToBox(Ant::Math::Vector3f(4.0f, 2.0f, 3.0f), box) == Catch::Approx(3.0f));

    const Ant::Math::Boxf reversed(Ant::Math::Vector3f(1.0f, 1.0f, 1.0f), Ant::Math::Vector3f(-1.0f, -1.0f, -1.0f));
    CHECK(Ant::Math::ClosestPointOnBox(Ant::Math::Vector3f(2.0f, 0.0f, 0.0f), reversed).IsNearlyEqual(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)));
}

TEST_CASE("GeometryQueries intersect line segments with planes", "[Math][GeometryQueries]")
{
    const Ant::Math::Planef plane(Ant::Math::Vector3f(0.0f, 0.0f, 1.0f), -5.0f);
    const Ant::Math::Vector3f start(0.0f, 0.0f, 1.0f);
    const Ant::Math::Vector3f end(0.0f, 0.0f, 9.0f);

    Ant::Math::Vector3f intersection;
    CHECK(Ant::Math::GetTForSegmentPlaneIntersect(start, end, plane) == Catch::Approx(0.5f));
    CHECK(Ant::Math::SegmentPlaneIntersection(start, end, plane, intersection));
    CHECK(intersection.IsNearlyEqual(Ant::Math::Vector3f(0.0f, 0.0f, 5.0f)));
    CHECK(Ant::Math::LinePlaneIntersection(start, end, plane).IsNearlyEqual(Ant::Math::Vector3f(0.0f, 0.0f, 5.0f)));
    CHECK_FALSE(Ant::Math::SegmentPlaneIntersection(
        Ant::Math::Vector3f(0.0f, 0.0f, 6.0f),
        Ant::Math::Vector3f(0.0f, 0.0f, 9.0f),
        plane,
        intersection));
}

TEST_CASE("GeometryQueries intersect spheres and line segments with boxes", "[Math][GeometryQueries]")
{
    const Ant::Math::Boxf box(Ant::Math::Vector3f(-1.0f, -1.0f, -1.0f), Ant::Math::Vector3f(1.0f, 1.0f, 1.0f));

    CHECK(Ant::Math::SphereAABBIntersection(Ant::Math::Spheref(Ant::Math::Vector3f(2.0f, 0.0f, 0.0f), 1.1f), box));
    CHECK_FALSE(Ant::Math::SphereAABBIntersection(Ant::Math::Spheref(Ant::Math::Vector3f(3.0f, 0.0f, 0.0f), 1.0f), box));
    CHECK(Ant::Math::LineBoxIntersection(
        box,
        Ant::Math::Vector3f(-2.0f, 0.0f, 0.0f),
        Ant::Math::Vector3f(2.0f, 0.0f, 0.0f)));
    CHECK_FALSE(Ant::Math::LineBoxIntersection(
        box,
        Ant::Math::Vector3f(-2.0f, 2.0f, 0.0f),
        Ant::Math::Vector3f(2.0f, 2.0f, 0.0f)));
}

TEST_CASE("GeometryQueries intersect line segments with triangles", "[Math][GeometryQueries]")
{
    const Ant::Math::Vector3f a(0.0f, 0.0f, 0.0f);
    const Ant::Math::Vector3f b(4.0f, 0.0f, 0.0f);
    const Ant::Math::Vector3f c(0.0f, 4.0f, 0.0f);

    Ant::Math::Vector3f intersection;
    Ant::Math::Vector3f normal;
    CHECK(Ant::Math::SegmentTriangleIntersection(
        Ant::Math::Vector3f(1.0f, 1.0f, 2.0f),
        Ant::Math::Vector3f(1.0f, 1.0f, -2.0f),
        a,
        b,
        c,
        intersection,
        normal));
    CHECK(intersection.IsNearlyEqual(Ant::Math::Vector3f(1.0f, 1.0f, 0.0f)));
    CHECK(normal.IsNearlyEqual(Ant::Math::Vector3f(0.0f, 0.0f, 1.0f)));

    CHECK_FALSE(Ant::Math::SegmentTriangleIntersection(
        Ant::Math::Vector3f(5.0f, 5.0f, 2.0f),
        Ant::Math::Vector3f(5.0f, 5.0f, -2.0f),
        a,
        b,
        c,
        intersection,
        normal));
}

TEST_CASE("GeometryQueries raycast planes with structured hits", "[Math][GeometryQueries]")
{
    const Ant::Math::Rayf ray(Ant::Math::Vector3f(0.0f, 0.0f, 3.0f), Ant::Math::Vector3f(0.0f, 0.0f, -2.0f));
    const Ant::Math::Planef plane(Ant::Math::Vector3f(0.0f, 0.0f, 1.0f), 0.0f);

    const Ant::Math::RaycastHitf hit = Ant::Math::RaycastPlane(ray, plane);
    CHECK(hit.Hit);
    CHECK(hit.Time == Catch::Approx(3.0f));
    CHECK(hit.Point.IsNearlyEqual(Ant::Math::Vector3f(0.0f, 0.0f, 0.0f)));
    CHECK(hit.Normal.IsNearlyEqual(Ant::Math::Vector3f(0.0f, 0.0f, 1.0f)));

    CHECK_FALSE(Ant::Math::RaycastPlane(
                    Ant::Math::Rayf(Ant::Math::Vector3f(0.0f, 0.0f, 3.0f), Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)),
                    plane)
                    .Hit);
}

TEST_CASE("GeometryQueries raycast spheres with structured hits", "[Math][GeometryQueries]")
{
    const Ant::Math::Spheref sphere(Ant::Math::Vector3f::Zero(), 1.0f);

    const Ant::Math::RaycastHitf hit = Ant::Math::RaycastSphere(
        Ant::Math::Rayf(Ant::Math::Vector3f(-5.0f, 0.0f, 0.0f), Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)),
        sphere);
    CHECK(hit.Hit);
    CHECK(hit.Time == Catch::Approx(4.0f));
    CHECK(hit.Point.IsNearlyEqual(Ant::Math::Vector3f(-1.0f, 0.0f, 0.0f)));
    CHECK(hit.Normal.IsNearlyEqual(Ant::Math::Vector3f(-1.0f, 0.0f, 0.0f)));

    const Ant::Math::RaycastHitf inside = Ant::Math::RaycastSphere(
        Ant::Math::Rayf(Ant::Math::Vector3f::Zero(), Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)),
        sphere);
    CHECK(inside.Hit);
    CHECK(inside.Time == Catch::Approx(0.0f));
    CHECK(inside.Normal.IsNearlyEqual(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)));

    const Ant::Math::RaycastHitf tangent = Ant::Math::RaycastSphere(
        Ant::Math::Rayf(Ant::Math::Vector3f(-5.0f, 1.0f, 0.0f), Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)),
        sphere);
    CHECK(tangent.Hit);
    CHECK(tangent.Time == Catch::Approx(5.0f));
    CHECK(tangent.Point.IsNearlyEqual(Ant::Math::Vector3f(0.0f, 1.0f, 0.0f)));
}

TEST_CASE("GeometryQueries raycast boxes with structured hits", "[Math][GeometryQueries]")
{
    const Ant::Math::Boxf box(Ant::Math::Vector3f(-1.0f, -1.0f, -1.0f), Ant::Math::Vector3f(1.0f, 1.0f, 1.0f));

    const Ant::Math::RaycastHitf hit = Ant::Math::RaycastBox(
        Ant::Math::Rayf(Ant::Math::Vector3f(-5.0f, 0.5f, 0.0f), Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)),
        box);
    CHECK(hit.Hit);
    CHECK(hit.Time == Catch::Approx(4.0f));
    CHECK(hit.Point.IsNearlyEqual(Ant::Math::Vector3f(-1.0f, 0.5f, 0.0f)));
    CHECK(hit.Normal.IsNearlyEqual(Ant::Math::Vector3f(-1.0f, 0.0f, 0.0f)));

    const Ant::Math::RaycastHitf inside = Ant::Math::RaycastBox(
        Ant::Math::Rayf(Ant::Math::Vector3f::Zero(), Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)),
        box);
    CHECK(inside.Hit);
    CHECK(inside.Time == Catch::Approx(0.0f));
    CHECK(inside.Normal.IsNearlyEqual(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)));

    CHECK_FALSE(Ant::Math::RaycastBox(
                    Ant::Math::Rayf(Ant::Math::Vector3f(-5.0f, 2.0f, 0.0f), Ant::Math::Vector3f(1.0f, 0.0f, 0.0f)),
                    box)
                    .Hit);
}

TEST_CASE("GeometryQueries raycast triangles with structured hits", "[Math][GeometryQueries]")
{
    const Ant::Math::Vector3f a(0.0f, 0.0f, 0.0f);
    const Ant::Math::Vector3f b(2.0f, 0.0f, 0.0f);
    const Ant::Math::Vector3f c(0.0f, 2.0f, 0.0f);

    const Ant::Math::RaycastHitf hit = Ant::Math::RaycastTriangle(
        Ant::Math::Rayf(Ant::Math::Vector3f(0.25f, 0.25f, 2.0f), Ant::Math::Vector3f(0.0f, 0.0f, -1.0f)),
        a,
        b,
        c);
    CHECK(hit.Hit);
    CHECK(hit.Time == Catch::Approx(2.0f));
    CHECK(hit.Point.IsNearlyEqual(Ant::Math::Vector3f(0.25f, 0.25f, 0.0f)));
    CHECK(hit.Normal.IsNearlyEqual(Ant::Math::Vector3f(0.0f, 0.0f, 1.0f)));

    CHECK_FALSE(Ant::Math::RaycastTriangle(
                    Ant::Math::Rayf(Ant::Math::Vector3f(3.0f, 3.0f, 2.0f), Ant::Math::Vector3f(0.0f, 0.0f, -1.0f)),
                    a,
                    b,
                    c)
                    .Hit);
}
