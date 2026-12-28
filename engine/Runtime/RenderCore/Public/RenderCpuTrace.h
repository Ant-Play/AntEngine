#pragma once

#include <chrono>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Render
{
    // Owned by the frame that requested timings. Each graph records only on
    // its own recording thread and never publishes pointers to pass objects.
    struct RenderCpuEvent
    {
        using Clock = std::chrono::steady_clock;
        std::string m_Name;
        Clock::time_point m_Begin;
        Clock::time_point m_End;
    };

    class RenderCpuScope final
    {
      public:
        RenderCpuScope(std::vector<RenderCpuEvent>* events, std::string_view name, std::string_view prefix = {})
        {
            if (!events || events->size() >= 80)
                return;
            m_Events = events;
            m_Index = events->size();
            events->push_back({std::string(prefix).append(name), RenderCpuEvent::Clock::now(), {}});
        }

        RenderCpuScope(const RenderCpuScope&) = delete;
        RenderCpuScope& operator=(const RenderCpuScope&) = delete;
        ~RenderCpuScope() { End(); }

        void End() noexcept
        {
            if (!m_Events) return;
            (*m_Events)[m_Index].m_End = RenderCpuEvent::Clock::now();
            m_Events = nullptr;
        }

      private:
        std::vector<RenderCpuEvent>* m_Events = nullptr;
        std::size_t m_Index = 0;
    };
}
