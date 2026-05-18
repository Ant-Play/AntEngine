#include <Ant/Math/Interval.h>
#include <Ant/Math/RangeSet.h>

#include <catch_amalgamated.hpp>

TEST_CASE("Interval honors open and closed endpoints", "[Math][Interval]")
{
    const Ant::Math::Interval<int> closed = Ant::Math::Interval<int>::Closed(1, 3);
    const Ant::Math::Interval<int> open = Ant::Math::Interval<int>::Open(1, 3);
    const Ant::Math::Interval<int> leftOpen = Ant::Math::Interval<int>::LeftOpen(1, 3);
    const Ant::Math::Interval<int> rightOpen = Ant::Math::Interval<int>::RightOpen(1, 3);

    CHECK(closed.Contains(1));
    CHECK(closed.Contains(3));
    CHECK_FALSE(open.Contains(1));
    CHECK(open.Contains(2));
    CHECK_FALSE(open.Contains(3));
    CHECK_FALSE(leftOpen.Contains(1));
    CHECK(leftOpen.Contains(3));
    CHECK(rightOpen.Contains(1));
    CHECK_FALSE(rightOpen.Contains(3));
    CHECK(Ant::Math::Interval<int>::Open(2, 2).IsEmpty());
}

TEST_CASE("Interval intersection preserves endpoint inclusivity", "[Math][Interval]")
{
    const Ant::Math::Interval<int> a = Ant::Math::Interval<int>::Closed(1, 5);
    const Ant::Math::Interval<int> b = Ant::Math::Interval<int>::RightOpen(5, 8);
    const Ant::Math::Interval<int> c = Ant::Math::Interval<int>::Open(5, 8);

    const Ant::Math::Interval<int> sharedPoint = a.Intersected(b);
    const Ant::Math::Interval<int> emptyTouch = a.Intersected(c);

    CHECK(a.Intersects(b));
    CHECK(sharedPoint.Contains(5));
    CHECK(sharedPoint.Min() == 5);
    CHECK(sharedPoint.Max() == 5);
    CHECK(sharedPoint.IsMinInclusive());
    CHECK(sharedPoint.IsMaxInclusive());
    CHECK_FALSE(a.Intersects(c));
    CHECK(emptyTouch.IsEmpty());
}

TEST_CASE("Interval difference can split around a removed middle", "[Math][Interval]")
{
    const Ant::Math::Interval<int> source = Ant::Math::Interval<int>::Closed(1, 10);
    const Ant::Math::Interval<int> removed = Ant::Math::Interval<int>::Closed(4, 6);

    const std::vector<Ant::Math::Interval<int>> pieces = source.Difference(removed);

    REQUIRE(pieces.size() == 2);
    CHECK(pieces[0].Min() == 1);
    CHECK(pieces[0].Max() == 4);
    CHECK(pieces[0].IsMinInclusive());
    CHECK_FALSE(pieces[0].IsMaxInclusive());
    CHECK(pieces[1].Min() == 6);
    CHECK(pieces[1].Max() == 10);
    CHECK_FALSE(pieces[1].IsMinInclusive());
    CHECK(pieces[1].IsMaxInclusive());
}

TEST_CASE("RangeSet add normalizes overlapping and touching intervals", "[Math][RangeSet]")
{
    Ant::Math::RangeSet<int> ranges;

    ranges.Add(Ant::Math::Interval<int>::Closed(5, 8));
    ranges.Add(Ant::Math::Interval<int>::LeftOpen(1, 5));
    ranges.Add(Ant::Math::Interval<int>::Open(8, 10));

    REQUIRE(ranges.Count() == 1);
    CHECK(ranges.Contains(2));
    CHECK(ranges.Contains(5));
    CHECK(ranges.Contains(8));
    CHECK_FALSE(ranges.Contains(1));
    CHECK_FALSE(ranges.Contains(10));
    CHECK(ranges.Intervals()[0].Min() == 1);
    CHECK(ranges.Intervals()[0].Max() == 10);
    CHECK_FALSE(ranges.Intervals()[0].IsMinInclusive());
    CHECK_FALSE(ranges.Intervals()[0].IsMaxInclusive());
}

TEST_CASE("RangeSet remove creates a normalized hole", "[Math][RangeSet]")
{
    Ant::Math::RangeSet<int> ranges;
    ranges.Add(Ant::Math::Interval<int>::Closed(1, 10));

    ranges.Remove(Ant::Math::Interval<int>::Open(4, 6));

    REQUIRE(ranges.Count() == 2);
    CHECK(ranges.Contains(4));
    CHECK_FALSE(ranges.Contains(5));
    CHECK(ranges.Contains(6));
    CHECK(ranges.Contains(Ant::Math::Interval<int>::Closed(1, 4)));
    CHECK_FALSE(ranges.Contains(Ant::Math::Interval<int>::Closed(4, 6)));
}

TEST_CASE("RangeSet intersect keeps only common coverage", "[Math][RangeSet]")
{
    Ant::Math::RangeSet<int> ranges;
    ranges.Add(Ant::Math::Interval<int>::Closed(1, 5));
    ranges.Add(Ant::Math::Interval<int>::Closed(8, 12));

    ranges.Intersect(Ant::Math::Interval<int>::Open(3, 9));

    REQUIRE(ranges.Count() == 2);
    CHECK_FALSE(ranges.Contains(3));
    CHECK(ranges.Contains(4));
    CHECK(ranges.Contains(5));
    CHECK(ranges.Contains(8));
    CHECK_FALSE(ranges.Contains(9));
    CHECK(ranges.Contains(Ant::Math::Interval<int>::RightOpen(8, 9)));
}
