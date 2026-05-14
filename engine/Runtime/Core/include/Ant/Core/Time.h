#pragma once

#include <chrono>
#include <cstdint>

namespace Ant::Core
{
    class TimeSpan
    {
    public:
        constexpr TimeSpan() noexcept = default;

        static constexpr TimeSpan FromSeconds(double seconds) noexcept
        {
            return TimeSpan(seconds);
        }

        static constexpr TimeSpan FromMilliseconds(double milliseconds) noexcept
        {
            return TimeSpan(milliseconds / 1000.0);
        }

        constexpr double GetTotalSeconds() const noexcept { return m_Seconds; }
        constexpr double GetTotalMilliseconds() const noexcept { return m_Seconds * 1000.0; }

    private:
        explicit constexpr TimeSpan(double seconds) noexcept
            : m_Seconds(seconds)
        {
        }

        double m_Seconds = 0.0;
    };

    class PlatformTime
    {
    public:
        static double Seconds() noexcept;
        static std::uint64_t Cycles64() noexcept;
        static double ToSeconds64(std::uint64_t cycles) noexcept;
        static std::uint64_t SecondsToCycles64(double seconds) noexcept;
    };

    class Timeout
    {
    public:
        explicit Timeout(TimeSpan duration) noexcept;

        bool HasExpired() const noexcept;
        TimeSpan GetRemainingTime() const noexcept;

    private:
        double m_ExpireTimeSeconds = 0.0;
    };
}
