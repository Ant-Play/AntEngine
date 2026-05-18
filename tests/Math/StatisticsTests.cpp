#include <Ant/Math/Statistics.h>

#include <catch_amalgamated.hpp>

TEST_CASE("RunningStatistics tracks count min max mean and variance", "[Math][Statistics]")
{
    Ant::Math::RunningStatistics stats;
    stats.AddSample(2.0f);
    stats.AddSample(4.0f);
    stats.AddSample(4.0f);
    stats.AddSample(4.0f);
    stats.AddSample(5.0f);
    stats.AddSample(5.0f);
    stats.AddSample(7.0f);
    stats.AddSample(9.0f);

    CHECK(stats.Count() == 8u);
    CHECK(stats.Min() == Catch::Approx(2.0f));
    CHECK(stats.Max() == Catch::Approx(9.0f));
    CHECK(stats.Mean() == Catch::Approx(5.0f));
    CHECK(stats.Variance() == Catch::Approx(4.0f));
    CHECK(stats.StandardDeviation() == Catch::Approx(2.0f));
}

TEST_CASE("MovingAverageWindow evicts old samples", "[Math][Statistics]")
{
    Ant::Math::MovingAverageWindow window(3u);
    window.AddSample(1.0f);
    window.AddSample(2.0f);
    window.AddSample(3.0f);
    CHECK(window.Count() == 3u);
    CHECK(window.Average() == Catch::Approx(2.0f));

    window.AddSample(10.0f);
    CHECK(window.Count() == 3u);
    CHECK(window.Average() == Catch::Approx(5.0f));
    CHECK(window.Min() == Catch::Approx(2.0f));
    CHECK(window.Max() == Catch::Approx(10.0f));
}

TEST_CASE("Statistics helpers reset cleanly", "[Math][Statistics]")
{
    Ant::Math::RunningStatistics stats;
    stats.AddSample(42.0f);
    stats.Reset();
    CHECK(stats.Count() == 0u);
    CHECK(stats.Mean() == Catch::Approx(0.0f));

    Ant::Math::MovingAverageWindow window(2u);
    window.AddSample(4.0f);
    window.Reset();
    CHECK(window.Count() == 0u);
    CHECK(window.Average() == Catch::Approx(0.0f));
}
