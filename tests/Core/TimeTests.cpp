#include <Ant/Core/App.h>
#include <Ant/Core/Time.h>

#include <catch_amalgamated.hpp>
#include <chrono>
#include <thread>

TEST_CASE("TimeSpan factories expose seconds and milliseconds", "[Core][Time]")
{
    const Ant::Core::TimeSpan span = Ant::Core::TimeSpan::FromMilliseconds(1500.0);

    CHECK(span.GetTotalSeconds() == Catch::Approx(1.5));
    CHECK(span.GetTotalMilliseconds() == Catch::Approx(1500.0));
}

TEST_CASE("PlatformTime uses a monotonic clock", "[Core][Time]")
{
    const double before = Ant::Core::PlatformTime::Seconds();
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const double after = Ant::Core::PlatformTime::Seconds();

    CHECK(after >= before);
}

TEST_CASE("Timeout expires after its duration", "[Core][Time]")
{
    Ant::Core::Timeout timeout(Ant::Core::TimeSpan::FromMilliseconds(10.0));
    std::this_thread::sleep_for(std::chrono::milliseconds(25));

    CHECK(timeout.HasExpired());
}

TEST_CASE("App tracks frame delta time", "[Core][App]")
{
    Ant::Core::App::ResetTime();
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    Ant::Core::App::UpdateTime();

    CHECK(Ant::Core::App::GetCurrentTime() >= Ant::Core::App::GetLastTime());
    CHECK(Ant::Core::App::GetDeltaTime() >= 0.0);
}
