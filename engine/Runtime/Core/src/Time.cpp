#include <Ant/Core/Time.h>

#include <algorithm>

namespace Ant::Core
{
    namespace
    {
        using Clock = std::chrono::steady_clock;
        const Clock::time_point StartTime = Clock::now();
    }

    double PlatformTime::Seconds() noexcept
    {
        const std::chrono::duration<double> elapsed = Clock::now() - StartTime;
        return elapsed.count();
    }

    std::uint64_t PlatformTime::Cycles64() noexcept
    {
        return static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - StartTime)
                .count());
    }

    double PlatformTime::ToSeconds64(std::uint64_t cycles) noexcept
    {
        return static_cast<double>(cycles) / 1'000'000'000.0;
    }

    std::uint64_t PlatformTime::SecondsToCycles64(double seconds) noexcept
    {
        return static_cast<std::uint64_t>(seconds * 1'000'000'000.0);
    }

    Timeout::Timeout(TimeSpan duration) noexcept
        : m_ExpireTimeSeconds(PlatformTime::Seconds() + duration.GetTotalSeconds())
    {
    }

    bool Timeout::HasExpired() const noexcept
    {
        return PlatformTime::Seconds() >= m_ExpireTimeSeconds;
    }

    TimeSpan Timeout::GetRemainingTime() const noexcept
    {
        const double remaining = std::max(0.0, m_ExpireTimeSeconds - PlatformTime::Seconds());
        return TimeSpan::FromSeconds(remaining);
    }
}
