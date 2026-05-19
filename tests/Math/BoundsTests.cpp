#include <Ant/Math/Bounds.h>

#include <catch_amalgamated.hpp>

TEST_CASE("Box2D normalizes endpoints and reports center extents and containment", "[Math][Bounds]")
{
    const Ant::Math::Box2D box(Ant::Math::Vector2f(10.0f, 20.0f), Ant::Math::Vector2f(-2.0f, 4.0f));

    CHECK_FALSE(box.IsEmpty());
    CHECK(box.Min().X() == Catch::Approx(-2.0f));
    CHECK(box.Min().Y() == Catch::Approx(4.0f));
    CHECK(box.Max().X() == Catch::Approx(10.0f));
    CHECK(box.Max().Y() == Catch::Approx(20.0f));
    CHECK(box.Center().X() == Catch::Approx(4.0f));
    CHECK(box.Center().Y() == Catch::Approx(12.0f));
    CHECK(box.Extents().X() == Catch::Approx(6.0f));
    CHECK(box.Extents().Y() == Catch::Approx(8.0f));
    CHECK(box.Contains(Ant::Math::Vector2f(-2.0f, 4.0f)));
    CHECK(box.Contains(Ant::Math::Vector2f(10.0f, 20.0f)));
    CHECK_FALSE(box.Contains(Ant::Math::Vector2f(10.1f, 20.0f)));
}

TEST_CASE("Box2D includes points intersects expands and unions", "[Math][Bounds]")
{
    Ant::Math::Box2D box = Ant::Math::Box2D::Empty();
    box.Include(Ant::Math::Vector2f(3.0f, -1.0f));
    box.Include(Ant::Math::Vector2f(-2.0f, 5.0f));

    const Ant::Math::Box2D overlap(Ant::Math::Vector2f(1.0f, 1.0f), Ant::Math::Vector2f(4.0f, 8.0f));
    const Ant::Math::Box2D separate(Ant::Math::Vector2f(10.0f, 10.0f), Ant::Math::Vector2f(12.0f, 12.0f));
    const Ant::Math::Box2D intersection = box.Intersected(overlap);
    const Ant::Math::Box2D united = box.Unioned(separate);
    const Ant::Math::Box2D expanded = box.Expanded(2.0f);

    CHECK(box.Min().X() == Catch::Approx(-2.0f));
    CHECK(box.Max().Y() == Catch::Approx(5.0f));
    CHECK(box.Intersects(overlap));
    CHECK_FALSE(box.Intersects(separate));
    CHECK(intersection.Min().X() == Catch::Approx(1.0f));
    CHECK(intersection.Min().Y() == Catch::Approx(1.0f));
    CHECK(intersection.Max().X() == Catch::Approx(3.0f));
    CHECK(intersection.Max().Y() == Catch::Approx(5.0f));
    CHECK(box.Intersected(separate).IsEmpty());
    CHECK(united.Max().X() == Catch::Approx(12.0f));
    CHECK(united.Max().Y() == Catch::Approx(12.0f));
    CHECK(expanded.Min().X() == Catch::Approx(-4.0f));
    CHECK(expanded.Max().Y() == Catch::Approx(7.0f));
}

TEST_CASE("BoxSphereBounds builds from boxes and spheres", "[Math][Bounds]")
{
    const Ant::Math::Boxf box = Ant::Math::Boxf::FromCenterExtents(
        Ant::Math::Vector3f(1.0f, 2.0f, 3.0f),
        Ant::Math::Vector3f(4.0f, 5.0f, 6.0f));
    const Ant::Math::BoxSphereBounds fromBox = Ant::Math::BoxSphereBounds::FromBox(box);
    const Ant::Math::BoxSphereBounds fromSphere = Ant::Math::BoxSphereBounds::FromSphere(
        Ant::Math::Spheref(Ant::Math::Vector3f(3.0f, 4.0f, 5.0f), 2.0f));

    CHECK(fromBox.Origin().IsNearlyEqual(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f)));
    CHECK(fromBox.BoxExtent().IsNearlyEqual(Ant::Math::Vector3f(4.0f, 5.0f, 6.0f)));
    CHECK(fromBox.SphereRadius() == Catch::Approx(Ant::Math::Vector3f(4.0f, 5.0f, 6.0f).Length()));
    CHECK(fromSphere.Origin().IsNearlyEqual(Ant::Math::Vector3f(3.0f, 4.0f, 5.0f)));
    CHECK(fromSphere.BoxExtent().IsNearlyEqual(Ant::Math::Vector3f(2.0f, 2.0f, 2.0f)));
    CHECK(fromSphere.SphereRadius() == Catch::Approx(2.0f));
}

TEST_CASE("BoxSphereBounds expands intersects and converts to primitives", "[Math][Bounds]")
{
    const Ant::Math::BoxSphereBounds a(
        Ant::Math::Vector3f(0.0f, 0.0f, 0.0f),
        Ant::Math::Vector3f(2.0f, 3.0f, 4.0f),
        5.0f);
    const Ant::Math::BoxSphereBounds b(
        Ant::Math::Vector3f(4.0f, 0.0f, 0.0f),
        Ant::Math::Vector3f(1.0f, 1.0f, 1.0f),
        2.0f);
    const Ant::Math::BoxSphereBounds c(
        Ant::Math::Vector3f(20.0f, 0.0f, 0.0f),
        Ant::Math::Vector3f(1.0f, 1.0f, 1.0f),
        2.0f);
    const Ant::Math::BoxSphereBounds expanded = a.Expanded(1.5f);

    CHECK(a.Contains(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f)));
    CHECK_FALSE(a.Contains(Ant::Math::Vector3f(4.0f, 4.0f, 4.0f)));
    CHECK(a.Intersects(b));
    CHECK_FALSE(a.Intersects(c));
    CHECK(expanded.BoxExtent().IsNearlyEqual(Ant::Math::Vector3f(3.5f, 4.5f, 5.5f)));
    CHECK(expanded.SphereRadius() == Catch::Approx(6.5f));
    CHECK(a.ToBox().Contains(Ant::Math::Vector3f(2.0f, 3.0f, 4.0f)));
    CHECK(a.ToSphere().Contains(Ant::Math::Vector3f(0.0f, 0.0f, 5.0f)));
}
