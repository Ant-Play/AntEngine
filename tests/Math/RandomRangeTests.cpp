#include <Ant/Math/Random.h>
#include <Ant/Math/Range.h>
#include <Ant/Math/UnitConversion.h>

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <limits>

TEST_CASE("RandomStream produces deterministic sequences", "[Math][Random]")
{
    Ant::Math::RandomStream first(12345);
    Ant::Math::RandomStream second(12345);
    Ant::Math::RandomStream different(54321);

    CHECK(first.NextUInt() == second.NextUInt());
    CHECK(first.NextUInt() == second.NextUInt());
    CHECK(first.NextUInt() != different.NextUInt());

    first.Seed(12345);
    second.Seed(12345);
    CHECK(first.NextUInt() == second.NextUInt());
}

TEST_CASE("RandomStream default seed matches explicit zero seed", "[Math][Random]")
{
    Ant::Math::RandomStream defaultStream;
    Ant::Math::RandomStream zeroStream(0);

    CHECK(defaultStream.InitialSeed() == 0);
    CHECK(defaultStream.NextUInt() == zeroStream.NextUInt());
    CHECK(defaultStream.NextUInt() == zeroStream.NextUInt());
}

TEST_CASE("RandomStream returns bounded values", "[Math][Random]")
{
    Ant::Math::RandomStream stream(7);

    for (int i = 0; i < 64; ++i)
    {
        const float unit = stream.NextFloat();
        CHECK(unit >= 0.0f);
        CHECK(unit < 1.0f);

        const int rangedInt = stream.RangeInt(-3, 3);
        CHECK(rangedInt >= -3);
        CHECK(rangedInt <= 3);

        const float rangedFloat = stream.RangeFloat(10.0f, 20.0f);
        CHECK(rangedFloat >= 10.0f);
        CHECK(rangedFloat < 20.0f);
    }

    CHECK(stream.RangeInt(5, 5) == 5);
    CHECK(stream.RangeInt(10, 5) >= 5);
    CHECK(stream.RangeInt(10, 5) <= 10);
    CHECK(stream.RangeFloat(2.0f, 2.0f) == Catch::Approx(2.0f));
}

TEST_CASE("Range normalizes closed intervals and clamps values", "[Math][Range]")
{
    const Ant::Math::Range<int> range(10, 3);

    CHECK_FALSE(range.IsEmpty());
    CHECK(range.Min() == 3);
    CHECK(range.Max() == 10);
    CHECK(range.Size() == 7);
    CHECK(range.Contains(3));
    CHECK(range.Contains(7));
    CHECK(range.Contains(10));
    CHECK_FALSE(range.Contains(11));
    CHECK(range.ClampValue(2) == 3);
    CHECK(range.ClampValue(20) == 10);
    CHECK(range.ClampValue(5) == 5);
}

TEST_CASE("Range handles empty intersections and unions", "[Math][Range]")
{
    const Ant::Math::Range<float> a(0.0f, 5.0f);
    const Ant::Math::Range<float> b(3.0f, 7.0f);
    const Ant::Math::Range<float> c(10.0f, 12.0f);

    const Ant::Math::Range<float> overlap = a.Intersected(b);
    const Ant::Math::Range<float> empty = a.Intersected(c);
    const Ant::Math::Range<float> united = a.Unioned(c);
    const Ant::Math::Range<float> shrunk = a.Expanded(-3.0f);

    CHECK(a.Overlaps(b));
    CHECK_FALSE(a.Overlaps(c));
    CHECK(overlap.Min() == Catch::Approx(3.0f));
    CHECK(overlap.Max() == Catch::Approx(5.0f));
    CHECK(empty.IsEmpty());
    CHECK(united.Min() == Catch::Approx(0.0f));
    CHECK(united.Max() == Catch::Approx(12.0f));
    CHECK(shrunk.IsEmpty());
    CHECK(Ant::Math::Range<float>::Empty().Unioned(b).Min() == Catch::Approx(3.0f));
}

TEST_CASE("Range handles numeric limits and invalid floating endpoints", "[Math][Range]")
{
    const Ant::Math::Range<int> fullInt(std::numeric_limits<int>::lowest(), std::numeric_limits<int>::max());
    const Ant::Math::Range<int> expanded = Ant::Math::Range<int>(
        std::numeric_limits<int>::lowest() + 1,
        std::numeric_limits<int>::max() - 1).Expanded(10);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const Ant::Math::Range<float> invalidMin(nan, 1.0f);
    const Ant::Math::Range<float> invalidMax(0.0f, nan);

    CHECK(fullInt.Size() == 4294967295ull);
    CHECK(fullInt.Contains(0));
    CHECK(expanded.Min() == std::numeric_limits<int>::lowest());
    CHECK(expanded.Max() == std::numeric_limits<int>::max());
    CHECK(invalidMin.IsEmpty());
    CHECK(invalidMax.IsEmpty());
    CHECK_FALSE(invalidMin.Contains(0.0f));
    CHECK_FALSE(invalidMax.Contains(0.0f));
}

TEST_CASE("UnitConversion converts distance angle and time units", "[Math][UnitConversion]")
{
    CHECK(Ant::Math::MetersToCentimeters(2.5f) == Catch::Approx(250.0f));
    CHECK(Ant::Math::CentimetersToMeters(250.0f) == Catch::Approx(2.5f));
    CHECK(Ant::Math::ConvertDistance(1.0f, Ant::Math::DistanceUnit::Kilometers, Ant::Math::DistanceUnit::Meters) == Catch::Approx(1000.0f));
    CHECK(Ant::Math::ConvertDistance(12.0f, Ant::Math::DistanceUnit::Inches, Ant::Math::DistanceUnit::Feet) == Catch::Approx(1.0f));
    CHECK(Ant::Math::ConvertAngle(0.5f, Ant::Math::AngleUnit::Revolutions, Ant::Math::AngleUnit::Degrees) == Catch::Approx(180.0f));
    CHECK(Ant::Math::ConvertAngle(Ant::Math::Pi, Ant::Math::AngleUnit::Radians, Ant::Math::AngleUnit::Degrees) == Catch::Approx(180.0f));
    CHECK(Ant::Math::ConvertTime(120000.0f, Ant::Math::TimeUnit::Milliseconds, Ant::Math::TimeUnit::Minutes) == Catch::Approx(2.0f));
    CHECK(Ant::Math::ConvertTime(2.0f, Ant::Math::TimeUnit::Hours, Ant::Math::TimeUnit::Seconds) == Catch::Approx(7200.0f));
}
