#include "Math/Bounds.h"
#include "Math/MathFwd.h"

#include <catch_amalgamated.hpp>

#include <type_traits>

namespace
{
    template <typename T>
    void CheckBox2NormalizesEndpoints()
    {
        const Ant::Math::TBox2<T> box(Ant::Math::TVector2<T>(T{ 10 }, T{ 20 }), Ant::Math::TVector2<T>(T{ -2 }, T{ 4 }));

        STATIC_REQUIRE(std::is_same_v<typename Ant::Math::TBox2<T>::FReal, T>);
        STATIC_REQUIRE(std::is_same_v<typename Ant::Math::TBox2<T>::VectorType, Ant::Math::TVector2<T>>);
        CHECK_FALSE(box.IsEmpty());
        CHECK(box.Min().X() == Catch::Approx(T{ -2 }));
        CHECK(box.Min().Y() == Catch::Approx(T{ 4 }));
        CHECK(box.Max().X() == Catch::Approx(T{ 10 }));
        CHECK(box.Max().Y() == Catch::Approx(T{ 20 }));
        CHECK(box.Center().X() == Catch::Approx(T{ 4 }));
        CHECK(box.Center().Y() == Catch::Approx(T{ 12 }));
        CHECK(box.Extents().X() == Catch::Approx(T{ 6 }));
        CHECK(box.Extents().Y() == Catch::Approx(T{ 8 }));
        CHECK(box.Contains(Ant::Math::TVector2<T>(T{ -2 }, T{ 4 })));
        CHECK(box.Contains(Ant::Math::TVector2<T>(T{ 10 }, T{ 20 })));
        CHECK_FALSE(box.Contains(Ant::Math::TVector2<T>(T{ 10.1 }, T{ 20 })));
    }

    template <typename T>
    void CheckBox2Operations()
    {
        Ant::Math::TBox2<T> box = Ant::Math::TBox2<T>::Empty();
        box.Include(Ant::Math::TVector2<T>(T{ 3 }, T{ -1 }));
        box.Include(Ant::Math::TVector2<T>(T{ -2 }, T{ 5 }));

        const Ant::Math::TBox2<T> overlap(Ant::Math::TVector2<T>(T{ 1 }, T{ 1 }), Ant::Math::TVector2<T>(T{ 4 }, T{ 8 }));
        const Ant::Math::TBox2<T> separate(Ant::Math::TVector2<T>(T{ 10 }, T{ 10 }), Ant::Math::TVector2<T>(T{ 12 }, T{ 12 }));
        const Ant::Math::TBox2<T> intersection = box.Intersected(overlap);
        const Ant::Math::TBox2<T> united = box.Unioned(separate);
        const Ant::Math::TBox2<T> expanded = box.Expanded(T{ 2 });

        CHECK(box.Min().X() == Catch::Approx(T{ -2 }));
        CHECK(box.Max().Y() == Catch::Approx(T{ 5 }));
        CHECK(box.Intersects(overlap));
        CHECK_FALSE(box.Intersects(separate));
        CHECK(intersection.Min().X() == Catch::Approx(T{ 1 }));
        CHECK(intersection.Min().Y() == Catch::Approx(T{ 1 }));
        CHECK(intersection.Max().X() == Catch::Approx(T{ 3 }));
        CHECK(intersection.Max().Y() == Catch::Approx(T{ 5 }));
        CHECK(box.Intersected(separate).IsEmpty());
        CHECK(united.Max().X() == Catch::Approx(T{ 12 }));
        CHECK(united.Max().Y() == Catch::Approx(T{ 12 }));
        CHECK(expanded.Min().X() == Catch::Approx(T{ -4 }));
        CHECK(expanded.Max().Y() == Catch::Approx(T{ 7 }));
    }

    template <typename T, typename TExtent>
    void CheckBoxSphereBoundsOperations()
    {
        const Ant::Math::TBox<T> box = Ant::Math::TBox<T>::FromCenterExtents(
            Ant::Math::TVector3<T>(T{ 1 }, T{ 2 }, T{ 3 }),
            Ant::Math::TVector3<T>(T{ 4 }, T{ 5 }, T{ 6 }));
        const Ant::Math::TBoxSphereBounds<T, TExtent> fromBox = Ant::Math::TBoxSphereBounds<T, TExtent>::FromBox(box);
        const Ant::Math::TBoxSphereBounds<T, TExtent> fromSphere = Ant::Math::TBoxSphereBounds<T, TExtent>::FromSphere(
            Ant::Math::TSphere<T>(Ant::Math::TVector3<T>(T{ 3 }, T{ 4 }, T{ 5 }), T{ 2 }));
        const Ant::Math::TBoxSphereBounds<T, TExtent> a(
            Ant::Math::TVector3<T>(T{}, T{}, T{}),
            Ant::Math::TVector3<TExtent>(TExtent{ 2 }, TExtent{ 3 }, TExtent{ 4 }),
            TExtent{ 5 });
        const Ant::Math::TBoxSphereBounds<T, TExtent> b(
            Ant::Math::TVector3<T>(T{ 4 }, T{}, T{}),
            Ant::Math::TVector3<TExtent>(TExtent{ 1 }, TExtent{ 1 }, TExtent{ 1 }),
            TExtent{ 2 });
        const Ant::Math::TBoxSphereBounds<T, TExtent> c(
            Ant::Math::TVector3<T>(T{ 20 }, T{}, T{}),
            Ant::Math::TVector3<TExtent>(TExtent{ 1 }, TExtent{ 1 }, TExtent{ 1 }),
            TExtent{ 2 });
        const Ant::Math::TBoxSphereBounds<T, TExtent> expanded = a.Expanded(TExtent{ 1.5 });

        STATIC_REQUIRE(std::is_same_v<typename Ant::Math::TBoxSphereBounds<T, TExtent>::FReal, T>);
        STATIC_REQUIRE(std::is_same_v<typename Ant::Math::TBoxSphereBounds<T, TExtent>::FExtentReal, TExtent>);
        STATIC_REQUIRE(std::is_same_v<typename Ant::Math::TBoxSphereBounds<T, TExtent>::VectorType, Ant::Math::TVector3<T>>);
        STATIC_REQUIRE(std::is_same_v<typename Ant::Math::TBoxSphereBounds<T, TExtent>::ExtentVectorType, Ant::Math::TVector3<TExtent>>);
        CHECK(fromBox.Origin().IsNearlyEqual(Ant::Math::TVector3<T>(T{ 1 }, T{ 2 }, T{ 3 })));
        CHECK(fromBox.BoxExtent().IsNearlyEqual(Ant::Math::TVector3<TExtent>(TExtent{ 4 }, TExtent{ 5 }, TExtent{ 6 })));
        CHECK(fromBox.SphereRadius() == Catch::Approx(Ant::Math::TVector3<TExtent>(TExtent{ 4 }, TExtent{ 5 }, TExtent{ 6 }).Length()));
        CHECK(fromSphere.Origin().IsNearlyEqual(Ant::Math::TVector3<T>(T{ 3 }, T{ 4 }, T{ 5 })));
        CHECK(fromSphere.BoxExtent().IsNearlyEqual(Ant::Math::TVector3<TExtent>(TExtent{ 2 }, TExtent{ 2 }, TExtent{ 2 })));
        CHECK(fromSphere.SphereRadius() == Catch::Approx(TExtent{ 2 }));
        CHECK(a.Contains(Ant::Math::TVector3<T>(T{ 1 }, T{ 2 }, T{ 3 })));
        CHECK_FALSE(a.Contains(Ant::Math::TVector3<T>(T{ 4 }, T{ 4 }, T{ 4 })));
        CHECK(a.Intersects(b));
        CHECK_FALSE(a.Intersects(c));
        CHECK(expanded.BoxExtent().IsNearlyEqual(Ant::Math::TVector3<TExtent>(TExtent{ 3.5 }, TExtent{ 4.5 }, TExtent{ 5.5 })));
        CHECK(expanded.SphereRadius() == Catch::Approx(TExtent{ 6.5 }));
        CHECK(a.ToBox().Contains(Ant::Math::TVector3<T>(T{ 2 }, T{ 3 }, T{ 4 })));
        CHECK(a.ToSphere().Contains(Ant::Math::TVector3<T>(T{}, T{}, T{ 5 })));
    }
}

TEST_CASE("TBox2 supports double and float scalar storage", "[Math][Bounds]")
{
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Box2D, Ant::Math::TBox2<Ant::Math::WorldReal>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Box2Df, Ant::Math::TBox2<float>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Box2Dd, Ant::Math::TBox2<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::FBox2D, Ant::Math::Box2D>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::FBox2f, Ant::Math::Box2Df>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::FBox2d, Ant::Math::Box2Dd>);

    CheckBox2NormalizesEndpoints<double>();
    CheckBox2NormalizesEndpoints<float>();
    CheckBox2Operations<double>();
    CheckBox2Operations<float>();
}

TEST_CASE("TBoxSphereBounds supports world render and compact extent storage", "[Math][Bounds]")
{
    STATIC_REQUIRE(std::is_same_v<Ant::Math::TBounds<float>, Ant::Math::TBoxSphereBounds<float>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::TBounds<double, float>, Ant::Math::TBoxSphereBounds<double, float>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Bounds, Ant::Math::TBounds<Ant::Math::WorldReal>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Bounds3f, Ant::Math::TBounds<Ant::Math::RenderReal>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::Bounds3d, Ant::Math::TBounds<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::CompactBounds3d, Ant::Math::TBounds<double, float>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::BoxSphereBounds, Ant::Math::TBoxSphereBounds<Ant::Math::WorldReal>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::BoxSphereBounds3f, Ant::Math::TBoxSphereBounds<float>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::BoxSphereBounds3d, Ant::Math::TBoxSphereBounds<double>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::CompactBoxSphereBounds3d, Ant::Math::TBoxSphereBounds<double, float>>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::FBoxSphereBounds, Ant::Math::BoxSphereBounds>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::FBoxSphereBounds3f, Ant::Math::BoxSphereBounds3f>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::FBoxSphereBounds3d, Ant::Math::BoxSphereBounds3d>);
    STATIC_REQUIRE(std::is_same_v<Ant::Math::FCompactBoxSphereBounds3d, Ant::Math::CompactBoxSphereBounds3d>);

    CheckBoxSphereBoundsOperations<double, double>();
    CheckBoxSphereBoundsOperations<float, float>();
    CheckBoxSphereBoundsOperations<double, float>();
}

TEST_CASE("Box2D normalizes endpoints and reports center extents and containment", "[Math][Bounds]")
{
    const Ant::Math::Box2Df box(Ant::Math::Vector2f(10.0f, 20.0f), Ant::Math::Vector2f(-2.0f, 4.0f));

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
    Ant::Math::Box2Df box = Ant::Math::Box2Df::Empty();
    box.Include(Ant::Math::Vector2f(3.0f, -1.0f));
    box.Include(Ant::Math::Vector2f(-2.0f, 5.0f));

    const Ant::Math::Box2Df overlap(Ant::Math::Vector2f(1.0f, 1.0f), Ant::Math::Vector2f(4.0f, 8.0f));
    const Ant::Math::Box2Df separate(Ant::Math::Vector2f(10.0f, 10.0f), Ant::Math::Vector2f(12.0f, 12.0f));
    const Ant::Math::Box2Df intersection = box.Intersected(overlap);
    const Ant::Math::Box2Df united = box.Unioned(separate);
    const Ant::Math::Box2Df expanded = box.Expanded(2.0f);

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
    const Ant::Math::BoxSphereBounds3f fromBox = Ant::Math::BoxSphereBounds3f::FromBox(box);
    const Ant::Math::BoxSphereBounds3f fromSphere = Ant::Math::BoxSphereBounds3f::FromSphere(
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
    const Ant::Math::BoxSphereBounds3f a(
        Ant::Math::Vector3f(0.0f, 0.0f, 0.0f),
        Ant::Math::Vector3f(2.0f, 3.0f, 4.0f),
        5.0f);
    const Ant::Math::BoxSphereBounds3f b(
        Ant::Math::Vector3f(4.0f, 0.0f, 0.0f),
        Ant::Math::Vector3f(1.0f, 1.0f, 1.0f),
        2.0f);
    const Ant::Math::BoxSphereBounds3f c(
        Ant::Math::Vector3f(20.0f, 0.0f, 0.0f),
        Ant::Math::Vector3f(1.0f, 1.0f, 1.0f),
        2.0f);
    const Ant::Math::BoxSphereBounds3f expanded = a.Expanded(1.5f);

    CHECK(a.Contains(Ant::Math::Vector3f(1.0f, 2.0f, 3.0f)));
    CHECK_FALSE(a.Contains(Ant::Math::Vector3f(4.0f, 4.0f, 4.0f)));
    CHECK(a.Intersects(b));
    CHECK_FALSE(a.Intersects(c));
    CHECK(expanded.BoxExtent().IsNearlyEqual(Ant::Math::Vector3f(3.5f, 4.5f, 5.5f)));
    CHECK(expanded.SphereRadius() == Catch::Approx(6.5f));
    CHECK(a.ToBox().Contains(Ant::Math::Vector3f(2.0f, 3.0f, 4.0f)));
    CHECK(a.ToSphere().Contains(Ant::Math::Vector3f(0.0f, 0.0f, 5.0f)));
}
