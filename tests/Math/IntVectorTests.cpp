#include "Math/IntVector.h"

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <limits>
#include <type_traits>

TEST_CASE("Integer coordinate types expose UE-style templates", "[Math][IntVector][Templates]")
{
    STATIC_CHECK(std::is_same_v<Ant::Math::TIntPoint<std::int32_t>, Ant::Math::IntPoint>);
    STATIC_CHECK(std::is_same_v<Ant::Math::TIntRect<std::int32_t>, Ant::Math::IntRect>);
    STATIC_CHECK(std::is_same_v<Ant::Math::TIntVector2<std::int32_t>, Ant::Math::IntVector2>);
    STATIC_CHECK(std::is_same_v<Ant::Math::TIntVector3<std::int32_t>, Ant::Math::IntVector3>);
    STATIC_CHECK(std::is_same_v<Ant::Math::TIntVector4<std::int32_t>, Ant::Math::IntVector4>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Int32Vector3, Ant::Math::IntVector3>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Int64Vector3, Ant::Math::TIntVector3<std::int64_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Uint32Vector3, Ant::Math::TIntVector3<std::uint32_t>>);
    STATIC_CHECK(std::is_same_v<Ant::Math::Uint64Vector3, Ant::Math::TIntVector3<std::uint64_t>>);

    const Ant::Math::TIntVector3<std::int64_t> large(5'000'000'000ll, -6'000'000'000ll, 7'000'000'000ll);
    CHECK(large.X() == 5'000'000'000ll);
    CHECK(large.Y() == -6'000'000'000ll);
    CHECK(large.Z() == 7'000'000'000ll);

    const Ant::Math::TIntVector3<std::uint32_t> unsignedValue(1u, 2u, 3u);
    CHECK((unsignedValue * 2u).Z() == 6u);
}

TEST_CASE("IntPoint supports construction arithmetic and clamping", "[Math][IntPoint]")
{
    const Ant::Math::IntPoint point(3, -4);
    const Ant::Math::IntPoint sum = Ant::Math::IntPoint(1, 2) + Ant::Math::IntPoint(3, 4);
    const Ant::Math::IntPoint difference = Ant::Math::IntPoint(10, 5) - Ant::Math::IntPoint(3, 9);
    const Ant::Math::IntPoint scaled = Ant::Math::IntPoint(2, -3) * 4;
    const Ant::Math::IntPoint clamped = Ant::Math::IntPoint(10, -10).Clamp(
        Ant::Math::IntPoint(0, 0),
        Ant::Math::IntPoint(5, 5));

    CHECK(point.X() == 3);
    CHECK(point.Y() == -4);
    CHECK(sum.X() == 4);
    CHECK(sum.Y() == 6);
    CHECK(difference.X() == 7);
    CHECK(difference.Y() == -4);
    CHECK(scaled.X() == 8);
    CHECK(scaled.Y() == -12);
    CHECK(clamped.X() == 5);
    CHECK(clamped.Y() == 0);
    CHECK(Ant::Math::IntPoint::Zero().X() == 0);
    CHECK(Ant::Math::IntPoint::Zero().Y() == 0);
}

TEST_CASE("IntVector types support arithmetic dot and cross operations", "[Math][IntVector]")
{
    const Ant::Math::IntVector2 v2(2, -3);
    const Ant::Math::IntVector3 a(1, 2, 3);
    const Ant::Math::IntVector3 b(4, -5, 6);
    const Ant::Math::IntVector3 cross = a.Cross(b);
    const Ant::Math::IntVector4 v4(1, -2, 3, -4);

    CHECK((v2 + Ant::Math::IntVector2(-5, 7)).X() == -3);
    CHECK(v2.Dot(Ant::Math::IntVector2(4, 5)) == -7);
    CHECK(a.Dot(b) == 12);
    CHECK(cross.X() == 27);
    CHECK(cross.Y() == 6);
    CHECK(cross.Z() == -13);
    CHECK((-v4).W() == 4);
    CHECK(v4.Dot(Ant::Math::IntVector4(2, 3, 4, 5)) == -12);
    CHECK(Ant::Math::IntVector4::Zero().W() == 0);
}

TEST_CASE("IntRect normalizes endpoints and supports inclusive containment", "[Math][IntRect]")
{
    const Ant::Math::IntRect rect(Ant::Math::IntPoint(10, 20), Ant::Math::IntPoint(0, 0));

    CHECK_FALSE(rect.IsEmpty());
    CHECK(rect.Min().X() == 0);
    CHECK(rect.Min().Y() == 0);
    CHECK(rect.Max().X() == 10);
    CHECK(rect.Max().Y() == 20);
    CHECK(rect.Width() == 10);
    CHECK(rect.Height() == 20);
    CHECK(rect.Size().X() == 10);
    CHECK(rect.Size().Y() == 20);
    CHECK(rect.Contains(Ant::Math::IntPoint(0, 0)));
    CHECK(rect.Contains(Ant::Math::IntPoint(10, 20)));
    CHECK(rect.Contains(Ant::Math::IntPoint(5, 7)));
    CHECK_FALSE(rect.Contains(Ant::Math::IntPoint(11, 20)));
}

TEST_CASE("IntRect intersects unions and handles empty rectangles", "[Math][IntRect]")
{
    const Ant::Math::IntRect rect(Ant::Math::IntPoint(0, 0), Ant::Math::IntPoint(10, 20));
    const Ant::Math::IntRect overlap(Ant::Math::IntPoint(5, -5), Ant::Math::IntPoint(15, 5));
    const Ant::Math::IntRect separate(Ant::Math::IntPoint(20, 20), Ant::Math::IntPoint(30, 30));
    const Ant::Math::IntRect intersection = rect.Intersected(overlap);
    const Ant::Math::IntRect emptyIntersection = rect.Intersected(separate);
    const Ant::Math::IntRect united = rect.Unioned(separate);

    CHECK(rect.Intersects(overlap));
    CHECK_FALSE(rect.Intersects(separate));
    CHECK(intersection.Min().X() == 5);
    CHECK(intersection.Min().Y() == 0);
    CHECK(intersection.Max().X() == 10);
    CHECK(intersection.Max().Y() == 5);
    CHECK(emptyIntersection.IsEmpty());
    CHECK(Ant::Math::IntRect::Empty().IsEmpty());
    CHECK(Ant::Math::IntRect::Empty().Unioned(rect).Max().Y() == 20);
    CHECK(united.Min().X() == 0);
    CHECK(united.Max().Y() == 30);
}

TEST_CASE("IntRect expansion saturates at integer limits", "[Math][IntRect]")
{
    const Ant::Math::IntRect nearLimits(
        Ant::Math::IntPoint(std::numeric_limits<int>::lowest() + 1, std::numeric_limits<int>::lowest() + 2),
        Ant::Math::IntPoint(std::numeric_limits<int>::max() - 1, std::numeric_limits<int>::max() - 2));
    const Ant::Math::IntRect expanded = nearLimits.Expanded(10);

    CHECK(expanded.Min().X() == std::numeric_limits<int>::lowest());
    CHECK(expanded.Min().Y() == std::numeric_limits<int>::lowest());
    CHECK(expanded.Max().X() == std::numeric_limits<int>::max());
    CHECK(expanded.Max().Y() == std::numeric_limits<int>::max());
}
