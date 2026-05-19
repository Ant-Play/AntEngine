#include <Ant/Math/AdvancedGeometry.h>

#include <catch_amalgamated.hpp>

#include <type_traits>

TEST_CASE("AdvancedGeometry exposes double defaults and explicit float aliases", "[Math][AdvancedGeometry]")
{
    STATIC_REQUIRE(std::is_same_v<Ant::Math::LineSegment, Ant::Math::TLineSegment<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::LineSegmentf, Ant::Math::TLineSegment<float>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::LineSegmentd, Ant::Math::TLineSegment<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Triangle, Ant::Math::TTriangle<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Trianglef, Ant::Math::TTriangle<float>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Triangled, Ant::Math::TTriangle<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Capsule, Ant::Math::TCapsule<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Capsulef, Ant::Math::TCapsule<float>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Capsuled, Ant::Math::TCapsule<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::OrientedBox, Ant::Math::TOrientedBox<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::OrientedBoxf, Ant::Math::TOrientedBox<float>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::OrientedBoxd, Ant::Math::TOrientedBox<double>>);

    const Ant::Math::LineSegment segment(
        Ant::Math::Vector3(0.0, 0.0, 0.0),
        Ant::Math::Vector3(0.0, 3.0, 4.0));
    CHECK(segment.Length() == Catch::Approx(5.0));

    const Ant::Math::LineSegmentf segmentf(
        Ant::Math::Vector3f(0.0f, 0.0f, 0.0f),
        Ant::Math::Vector3f(0.0f, 0.0f, 2.0f));
    CHECK(segmentf.Length() == Catch::Approx(2.0f));
}

TEST_CASE("LineSegment reports direction length midpoint and bounds", "[Math][AdvancedGeometry]")
{
    const Ant::Math::LineSegmentf segment(
        Ant::Math::Vector3f(1.0f, 2.0f, 3.0f),
        Ant::Math::Vector3f(4.0f, 6.0f, 3.0f));

    CHECK(segment.Start().IsNearlyEqual(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f)));
    CHECK(segment.End().IsNearlyEqual(Ant::Math::Vector3f(4.0f, 6.0f, 3.0f)));
    CHECK(segment.Direction().IsNearlyEqual(Ant::Math::Vector3f(0.6f, 0.8f, 0.0f)));
    CHECK(segment.Length() == Catch::Approx(5.0f));
    CHECK(segment.PointAt(0.5f).IsNearlyEqual(Ant::Math::Vector3f(2.5f, 4.0f, 3.0f)));
    CHECK(segment.Bounds().Min().IsNearlyEqual(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f)));
    CHECK(segment.Bounds().Max().IsNearlyEqual(Ant::Math::Vector3f(4.0f, 6.0f, 3.0f)));
}

TEST_CASE("Triangle reports normal area plane and bounds", "[Math][AdvancedGeometry]")
{
    const Ant::Math::Trianglef triangle(
        Ant::Math::Vector3f(0.0f, 0.0f, 0.0f),
        Ant::Math::Vector3f(4.0f, 0.0f, 0.0f),
        Ant::Math::Vector3f(0.0f, 3.0f, 0.0f));

    CHECK(triangle.Normal().IsNearlyEqual(Ant::Math::Vector3f(0.0f, 0.0f, 1.0f)));
    CHECK(triangle.Area() == Catch::Approx(6.0f));
    CHECK(triangle.Plane().Normal().IsNearlyEqual(Ant::Math::Vector3f(0.0f, 0.0f, 1.0f)));
    CHECK(triangle.Plane().Distance() == Catch::Approx(0.0f));
    CHECK(triangle.Bounds().Min().IsNearlyEqual(Ant::Math::Vector3f(0.0f, 0.0f, 0.0f)));
    CHECK(triangle.Bounds().Max().IsNearlyEqual(Ant::Math::Vector3f(4.0f, 3.0f, 0.0f)));
}

TEST_CASE("Capsule clamps radius contains points and builds conservative bounds", "[Math][AdvancedGeometry]")
{
    const Ant::Math::Capsulef capsule(
        Ant::Math::Vector3f(0.0f, 0.0f, 0.0f),
        Ant::Math::Vector3f(0.0f, 0.0f, 10.0f),
        2.0f);
    const Ant::Math::Capsulef clamped(
        Ant::Math::Vector3f::Zero(),
        Ant::Math::Vector3f(0.0f, 0.0f, 1.0f),
        -5.0f);

    CHECK(capsule.Segment().Length() == Catch::Approx(10.0f));
    CHECK(capsule.Radius() == Catch::Approx(2.0f));
    CHECK(capsule.Contains(Ant::Math::Vector3f(1.0f, 0.0f, 5.0f)));
    CHECK(capsule.Contains(Ant::Math::Vector3f(0.0f, 0.0f, -1.5f)));
    CHECK_FALSE(capsule.Contains(Ant::Math::Vector3f(3.0f, 0.0f, 5.0f)));
    CHECK(capsule.Bounds().Min().IsNearlyEqual(Ant::Math::Vector3f(-2.0f, -2.0f, -2.0f)));
    CHECK(capsule.Bounds().Max().IsNearlyEqual(Ant::Math::Vector3f(2.0f, 2.0f, 12.0f)));
    CHECK(clamped.Radius() == Catch::Approx(0.0f));
}

TEST_CASE("OrientedBox contains rotated points and creates conservative bounds", "[Math][AdvancedGeometry]")
{
    const Ant::Math::OrientedBoxf box(
        Ant::Math::Vector3f(10.0f, 0.0f, 0.0f),
        Ant::Math::Vector3f(2.0f, 1.0f, 3.0f),
        Ant::Math::Quaternionf::FromAxisAngleDegrees(Ant::Math::Vector3f(0.0f, 0.0f, 1.0f), 90.0f));

    CHECK(box.Center().IsNearlyEqual(Ant::Math::Vector3f(10.0f, 0.0f, 0.0f)));
    CHECK(box.Extents().IsNearlyEqual(Ant::Math::Vector3f(2.0f, 1.0f, 3.0f)));
    CHECK(box.Contains(Ant::Math::Vector3f(10.0f, 1.5f, 0.0f)));
    CHECK_FALSE(box.Contains(Ant::Math::Vector3f(12.0f, 0.0f, 0.0f)));
    CHECK(box.Bounds().Min().IsNearlyEqual(Ant::Math::Vector3f(9.0f, -2.0f, -3.0f)));
    CHECK(box.Bounds().Max().IsNearlyEqual(Ant::Math::Vector3f(11.0f, 2.0f, 3.0f)));
}

TEST_CASE("Frustum contains points and intersects spheres", "[Math][AdvancedGeometry]")
{
    const Ant::Math::Frustum frustum(
        Ant::Math::Planef(Ant::Math::Vector3f(1.0f, 0.0f, 0.0f), 1.0f),
        Ant::Math::Planef(Ant::Math::Vector3f(-1.0f, 0.0f, 0.0f), 1.0f),
        Ant::Math::Planef(Ant::Math::Vector3f(0.0f, 1.0f, 0.0f), 1.0f),
        Ant::Math::Planef(Ant::Math::Vector3f(0.0f, -1.0f, 0.0f), 1.0f),
        Ant::Math::Planef(Ant::Math::Vector3f(0.0f, 0.0f, 1.0f), -1.0f),
        Ant::Math::Planef(Ant::Math::Vector3f(0.0f, 0.0f, -1.0f), 10.0f));

    CHECK(frustum.Contains(Ant::Math::Vector3f(0.0f, 0.0f, 5.0f)));
    CHECK_FALSE(frustum.Contains(Ant::Math::Vector3f(2.0f, 0.0f, 5.0f)));
    CHECK(frustum.Intersects(Ant::Math::Spheref(Ant::Math::Vector3f(1.5f, 0.0f, 5.0f), 0.75f)));
    CHECK_FALSE(frustum.Intersects(Ant::Math::Spheref(Ant::Math::Vector3f(3.0f, 0.0f, 5.0f), 0.5f)));
}
