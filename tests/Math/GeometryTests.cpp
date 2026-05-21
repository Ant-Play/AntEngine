#include "Math/Geometry.h"

#include <catch_amalgamated.hpp>

#include <type_traits>

TEST_CASE("Geometry aliases follow the world render double scalar policy", "[Math][Geometry]")
{
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Ray, Ant::Math::TRay<Ant::Math::WorldReal>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Rayf, Ant::Math::TRay<Ant::Math::RenderReal>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Rayd, Ant::Math::TRay<double>>);

    STATIC_REQUIRE(std::is_same_v<Ant::Math::Plane, Ant::Math::TPlane<Ant::Math::WorldReal>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Planef, Ant::Math::TPlane<Ant::Math::RenderReal>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Planed, Ant::Math::TPlane<double>>);

    STATIC_REQUIRE(std::is_same_v<Ant::Math::Sphere, Ant::Math::TSphere<Ant::Math::WorldReal>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Spheref, Ant::Math::TSphere<Ant::Math::RenderReal>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Sphered, Ant::Math::TSphere<double>>);

    STATIC_REQUIRE(std::is_same_v<Ant::Math::Box, Ant::Math::TBox<Ant::Math::WorldReal>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Boxf, Ant::Math::TBox<Ant::Math::RenderReal>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Boxd, Ant::Math::TBox<double>>);
}

TEST_CASE("Ray normalizes direction and evaluates points by distance", "[Math][Geometry][Ray]")
{
    const Ant::Math::Ray ray(
        Ant::Math::Vector3(1.0f, 2.0f, 3.0f),
        Ant::Math::Vector3(0.0f, 3.0f, 4.0f));

    CHECK(ray.Origin().IsNearlyEqual(Ant::Math::Vector3(1.0f, 2.0f, 3.0f)));
    CHECK(ray.Direction().IsNearlyEqual(Ant::Math::Vector3(0.0, 0.6, 0.8)));

    const Ant::Math::Vector3 point = ray.PointAt(10.0f);

    CHECK(point.IsNearlyEqual(Ant::Math::Vector3(1.0f, 8.0f, 11.0f)));

    const Ant::Math::Ray smallDirectionRay(Ant::Math::Vector3::Zero(), Ant::Math::Vector3(0.00001f, 0.0f, 0.0f));
    CHECK(smallDirectionRay.Direction().IsNearlyEqual(Ant::Math::Vector3(1.0f, 0.0f, 0.0f)));
}

TEST_CASE("Plane measures signed distance and projects points", "[Math][Geometry][Plane]")
{
    const Ant::Math::Plane plane(Ant::Math::Vector3(0.0f, 0.0f, 1.0f), -2.0f);

    CHECK(plane.Normal().IsNearlyEqual(Ant::Math::Vector3(0.0f, 0.0f, 1.0f)));
    CHECK(plane.Distance() == Catch::Approx(-2.0f));
    CHECK(plane.SignedDistanceTo(Ant::Math::Vector3(5.0f, -1.0f, 7.0f)) == Catch::Approx(5.0f));

    const Ant::Math::Vector3 projected = plane.ProjectPoint(Ant::Math::Vector3(5.0f, -1.0f, 7.0f));

    CHECK(projected.IsNearlyEqual(Ant::Math::Vector3(5.0f, -1.0f, 2.0f)));
}

TEST_CASE("Plane can be built from a point and normal", "[Math][Geometry][Plane]")
{
    const Ant::Math::Plane plane(
        Ant::Math::Vector3(2.0f, 3.0f, 4.0f),
        Ant::Math::Vector3(0.0f, 2.0f, 0.0f));

    CHECK(plane.Normal().IsNearlyEqual(Ant::Math::Vector3(0.0f, 1.0f, 0.0f)));
    CHECK(plane.Distance() == Catch::Approx(-3.0f));
    CHECK(plane.SignedDistanceTo(Ant::Math::Vector3(2.0f, 8.0f, 4.0f)) == Catch::Approx(5.0f));
    CHECK(plane.IsNearlyEqual(Ant::Math::Plane(Ant::Math::Vector3(0.0f, 1.0f, 0.0f), -3.0f)));

    const Ant::Math::Plane zeroNormal(Ant::Math::Vector3::Zero(), 5.0f);
    CHECK(zeroNormal.Normal().IsNearlyZero());
    CHECK(zeroNormal.Distance() == Catch::Approx(0.0f));
    CHECK(zeroNormal.SignedDistanceTo(Ant::Math::Vector3(1.0f, 2.0f, 3.0f)) == Catch::Approx(0.0f));

    const Ant::Math::Plane smallNormal(Ant::Math::Vector3(0.00001f, 0.0f, 0.0f), -0.00002f);
    CHECK(smallNormal.Normal().IsNearlyEqual(Ant::Math::Vector3(1.0f, 0.0f, 0.0f)));
    CHECK(smallNormal.Distance() == Catch::Approx(-2.0f));
}

TEST_CASE("Sphere contains points, intersects spheres, and expands", "[Math][Geometry][Sphere]")
{
    const Ant::Math::Sphere sphere(Ant::Math::Vector3(1.0f, 2.0f, 3.0f), 5.0f);

    CHECK(sphere.Center().IsNearlyEqual(Ant::Math::Vector3(1.0f, 2.0f, 3.0f)));
    CHECK(sphere.Radius() == Catch::Approx(5.0f));
    CHECK(sphere.Contains(Ant::Math::Vector3(1.0f, 2.0f, 8.0f)));
    CHECK_FALSE(sphere.Contains(Ant::Math::Vector3(1.0f, 2.0f, 8.1f)));
    CHECK(sphere.Intersects(Ant::Math::Sphere(Ant::Math::Vector3(10.0f, 2.0f, 3.0f), 4.0f)));
    CHECK_FALSE(sphere.Intersects(Ant::Math::Sphere(Ant::Math::Vector3(11.1f, 2.0f, 3.0f), 1.0f)));
    CHECK(sphere.DistanceTo(Ant::Math::Vector3(1.0f, 2.0f, 10.0f)) == Catch::Approx(2.0f));
    CHECK(sphere.DistanceTo(Ant::Math::Vector3(1.0f, 2.0f, 3.0f)) == Catch::Approx(0.0f));

    const Ant::Math::Sphere expanded = sphere.Expanded(2.5f);

    CHECK(expanded.Center().IsNearlyEqual(sphere.Center()));
    CHECK(expanded.Radius() == Catch::Approx(7.5f));

    const Ant::Math::Sphere clamped(Ant::Math::Vector3::Zero(), -2.0f);
    CHECK(clamped.Radius() == Catch::Approx(0.0f));
    CHECK(clamped.Contains(Ant::Math::Vector3::Zero()));
    CHECK_FALSE(clamped.Contains(Ant::Math::Vector3(0.1f, 0.0f, 0.0f)));
    CHECK(sphere.Expanded(-10.0f).Radius() == Catch::Approx(0.0f));
}

TEST_CASE("Box reports center, extents, containment, and intersections", "[Math][Geometry][Box]")
{
    const Ant::Math::Box box(
        Ant::Math::Vector3(-1.0f, -2.0f, -3.0f),
        Ant::Math::Vector3(5.0f, 6.0f, 7.0f));

    CHECK(box.Min().IsNearlyEqual(Ant::Math::Vector3(-1.0f, -2.0f, -3.0f)));
    CHECK(box.Max().IsNearlyEqual(Ant::Math::Vector3(5.0f, 6.0f, 7.0f)));
    CHECK(box.Center().IsNearlyEqual(Ant::Math::Vector3(2.0f, 2.0f, 2.0f)));
    CHECK(box.Extents().IsNearlyEqual(Ant::Math::Vector3(3.0f, 4.0f, 5.0f)));
    CHECK(box.Contains(Ant::Math::Vector3(-1.0f, 2.0f, 7.0f)));
    CHECK_FALSE(box.Contains(Ant::Math::Vector3(-1.1f, 2.0f, 7.0f)));
    CHECK(box.Contains(Ant::Math::Box(Ant::Math::Vector3(0.0f, 0.0f, 0.0f), Ant::Math::Vector3(1.0f, 1.0f, 1.0f))));
    CHECK_FALSE(box.Contains(Ant::Math::Box(Ant::Math::Vector3(0.0f, 0.0f, 0.0f), Ant::Math::Vector3(6.0f, 1.0f, 1.0f))));
    CHECK(box.Intersects(Ant::Math::Box(Ant::Math::Vector3(5.0f, 6.0f, 7.0f), Ant::Math::Vector3(8.0f, 9.0f, 10.0f))));
    CHECK_FALSE(box.Intersects(Ant::Math::Box(Ant::Math::Vector3(5.1f, 6.0f, 7.0f), Ant::Math::Vector3(8.0f, 9.0f, 10.0f))));
}

TEST_CASE("Box expands, includes points, and builds from center extents", "[Math][Geometry][Box]")
{
    const Ant::Math::Box box(
        Ant::Math::Vector3(-1.0f, -2.0f, -3.0f),
        Ant::Math::Vector3(5.0f, 6.0f, 7.0f));

    const Ant::Math::Box expanded = box.Expanded(2.0f);

    CHECK(expanded.Min().IsNearlyEqual(Ant::Math::Vector3(-3.0f, -4.0f, -5.0f)));
    CHECK(expanded.Max().IsNearlyEqual(Ant::Math::Vector3(7.0f, 8.0f, 9.0f)));

    Ant::Math::Box included = box;
    included.Include(Ant::Math::Vector3(-4.0f, 1.0f, 10.0f));

    CHECK(included.Min().IsNearlyEqual(Ant::Math::Vector3(-4.0f, -2.0f, -3.0f)));
    CHECK(included.Max().IsNearlyEqual(Ant::Math::Vector3(5.0f, 6.0f, 10.0f)));

    const Ant::Math::Box fromCenter = Ant::Math::Box::FromCenterExtents(
        Ant::Math::Vector3(10.0f, 20.0f, 30.0f),
        Ant::Math::Vector3(1.0f, 2.0f, 3.0f));

    CHECK(fromCenter.Min().IsNearlyEqual(Ant::Math::Vector3(9.0f, 18.0f, 27.0f)));
    CHECK(fromCenter.Max().IsNearlyEqual(Ant::Math::Vector3(11.0f, 22.0f, 33.0f)));
}
