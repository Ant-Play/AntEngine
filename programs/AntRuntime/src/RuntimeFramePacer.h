#pragma once

#include <chrono>
#include <cstdint>

namespace Ant::Game
{
    enum class FramePacingWait { None, WindowsHighResolution, Windows, Portable, Count };

    struct FramePacingSample
    {
        using Clock = std::chrono::steady_clock;
        Clock::time_point m_Ready, m_Deadline, m_Resume;
        std::uint64_t m_SkippedDeadlines = 0;
        FramePacingWait m_Wait = FramePacingWait::None;
    };

    class RuntimeFramePacer final
    {
    public:
        explicit RuntimeFramePacer(std::uint32_t frequency);
        ~RuntimeFramePacer();
        RuntimeFramePacer(const RuntimeFramePacer&) = delete;
        RuntimeFramePacer& operator=(const RuntimeFramePacer&) = delete;

        [[nodiscard]] FramePacingSample Align();

    private:
        using Clock = FramePacingSample::Clock;
        [[nodiscard]] FramePacingWait WaitUntil(Clock::time_point deadline) const;

        Clock::duration m_Period;
        Clock::time_point m_NextDeadline;
#if defined(_WIN32)
        void* m_Timer = nullptr;
        FramePacingWait m_TimerKind = FramePacingWait::WindowsHighResolution;
#endif
    };
}
