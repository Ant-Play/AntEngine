#pragma once

#include <algorithm>
#include <cmath>
#include <utility>

namespace Ant::Game
{
    class GameplayClock final
    {
      public:
        static constexpr int SimulationsPerSecond = 60;
        static constexpr double StepSeconds = 1.0 / SimulationsPerSecond;

        [[nodiscard]] bool AddFrame(double seconds) noexcept
        {
            if (!std::isfinite(seconds) || seconds < 0)
                return false;
            if (!m_bPaused)
                m_Accumulator += std::min(seconds, 0.25);
            return true;
        }

        [[nodiscard]] bool ConsumeStep() noexcept
        {
            if (m_bPaused)
                return std::exchange(m_bSingleStep, false);
            if (m_Accumulator + 1e-10 < StepSeconds)
                return false;
            m_Accumulator = std::max(0.0, m_Accumulator - StepSeconds);
            return true;
        }

        [[nodiscard]] bool SetPaused(bool paused) noexcept
        {
            if (std::exchange(m_bPaused, paused) == paused)
                return false;
            m_Accumulator = 0;
            m_bSingleStep = false;
            return true;
        }

        void RequestSingleStep() noexcept
        {
            m_bSingleStep = m_bPaused;
        }
        [[nodiscard]] bool IsPaused() const noexcept
        {
            return m_bPaused;
        }

      private:
        double m_Accumulator = 0;
        bool m_bPaused = false;
        bool m_bSingleStep = false;
    };
} // namespace Ant::Game
