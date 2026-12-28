#include "RuntimeFramePacer.h"

#include <algorithm>
#include <thread>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#endif

namespace Ant::Game
{
    RuntimeFramePacer::RuntimeFramePacer(std::uint32_t frequency)
        : m_Period(std::chrono::duration_cast<Clock::duration>(std::chrono::seconds(1)) / frequency)
    {
#if defined(_WIN32)
        constexpr DWORD access = TIMER_MODIFY_STATE | SYNCHRONIZE;
        m_Timer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, access);
        if (!m_Timer)
        {
            m_Timer = CreateWaitableTimerExW(nullptr, nullptr, 0, access);
            m_TimerKind = FramePacingWait::Windows;
        }
#endif
    }

    RuntimeFramePacer::~RuntimeFramePacer()
    {
#if defined(_WIN32)
        if (m_Timer) CloseHandle(m_Timer);
#endif
    }

    FramePacingWait RuntimeFramePacer::WaitUntil(Clock::time_point deadline) const
    {
#if defined(_WIN32)
        if (m_Timer)
        {
            const auto remaining = deadline - Clock::now();
            if (remaining <= Clock::duration::zero()) return FramePacingWait::None;

            // A short guard covers the timer's normal wake-up error. Yield
            // only at the end of a high-resolution wait; never change the
            // system timer period or busy-wait an entire frame.
            const auto guard = m_TimerKind == FramePacingWait::WindowsHighResolution
                ? (std::min)(m_Period / 16, std::chrono::duration_cast<Clock::duration>(std::chrono::microseconds(400)))
                : Clock::duration::zero();
            // Convert the remaining monotonic delay to a one-shot relative Win32 due time.
            using TimerTick = std::chrono::duration<std::int64_t, std::ratio<1, 10'000'000>>;
            LARGE_INTEGER due{};
            if (remaining > guard)
            {
                due.QuadPart = -std::chrono::ceil<TimerTick>(remaining - guard).count();
                if (!SetWaitableTimer(m_Timer, &due, 0, nullptr, nullptr, FALSE) ||
                    WaitForSingleObject(m_Timer, INFINITE) != WAIT_OBJECT_0 || Clock::now() < deadline - guard)
                {
                    std::this_thread::sleep_until(deadline);
                    return FramePacingWait::Portable;
                }
            }
            while (Clock::now() < deadline) std::this_thread::yield();
            return m_TimerKind;
        }
#endif
        std::this_thread::sleep_until(deadline);
        return FramePacingWait::Portable;
    }

    FramePacingSample RuntimeFramePacer::Align()
    {
        const auto ready = Clock::now();
        if (m_NextDeadline == Clock::time_point{}) m_NextDeadline = ready;
        FramePacingSample sample{.m_Ready = ready, .m_Deadline = m_NextDeadline, .m_Resume = ready};
        if (ready < sample.m_Deadline)
        {
            sample.m_Wait = WaitUntil(sample.m_Deadline);
            sample.m_Resume = Clock::now();
        }

        // A late frame presents immediately. Advance the phase to the first future deadline.
        m_NextDeadline = sample.m_Deadline + m_Period;
        if (sample.m_Resume >= m_NextDeadline)
        {
            const auto skipped = (sample.m_Resume - m_NextDeadline) / m_Period + 1;
            sample.m_SkippedDeadlines = static_cast<std::uint64_t>(skipped);
            m_NextDeadline += m_Period * skipped;
        }
        // Keep the phase correction for sub-millisecond jitter, but do not
        // repay a missed deadline by presenting the following frame in a
        // burst. This changes pacing only; simulation still uses wall time.
        const auto correction = (std::min)(m_Period / 16,
            std::chrono::duration_cast<Clock::duration>(std::chrono::microseconds(500)));
        m_NextDeadline = (std::max)(m_NextDeadline, sample.m_Resume + m_Period - correction);
        return sample;
    }
}
