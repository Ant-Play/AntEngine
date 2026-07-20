#include "SceneLifecycle.h"

#include <limits>

namespace Ant::Scene
{
    void SceneLifecycleDiagnostics::Reserve(std::size_t capacity)
    {
        m_Warnings.reserve(capacity);
    }

    void SceneLifecycleDiagnostics::Add(SceneLifecycleWarning warning) noexcept
    {
        if (m_Warnings.size() >= m_Warnings.capacity())
        {
            if (m_DroppedWarningCount < std::numeric_limits<std::size_t>::max())
            {
                ++m_DroppedWarningCount;
            }
            return;
        }

        try
        {
            m_Warnings.push_back(warning);
        }
        catch (...)
        {
            if (m_DroppedWarningCount < std::numeric_limits<std::size_t>::max())
            {
                ++m_DroppedWarningCount;
            }
        }
    }

    const std::vector<SceneLifecycleWarning>& SceneLifecycleDiagnostics::GetWarnings() const noexcept
    {
        return m_Warnings;
    }

    std::size_t SceneLifecycleDiagnostics::GetDroppedWarningCount() const noexcept
    {
        return m_DroppedWarningCount;
    }
}
