#include "SceneLifecycle.h"

#include <limits>

namespace Ant::Scene
{
    namespace
    {
        const std::vector<SceneLifecycleWarning> GEmptyLifecycleWarnings;
    }

    SceneLifecycleDiagnostics::SceneLifecycleDiagnostics(
        const SceneLifecycleDiagnostics& other)
        : m_DroppedWarningCount(other.m_DroppedWarningCount)
    {
        if (other.m_Warnings != nullptr)
        {
            m_Warnings = Ant::MakeUnique<std::vector<SceneLifecycleWarning>>(
                *other.m_Warnings);
        }
    }

    SceneLifecycleDiagnostics& SceneLifecycleDiagnostics::operator=(
        const SceneLifecycleDiagnostics& other)
    {
        if (this == &other)
        {
            return *this;
        }

        Ant::UniquePtr<std::vector<SceneLifecycleWarning>> replacement;
        if (other.m_Warnings != nullptr)
        {
            replacement = Ant::MakeUnique<std::vector<SceneLifecycleWarning>>(
                *other.m_Warnings);
        }
        m_Warnings = std::move(replacement);
        m_DroppedWarningCount = other.m_DroppedWarningCount;
        return *this;
    }

    void SceneLifecycleDiagnostics::Reserve(std::size_t capacity)
    {
        if (capacity == 0)
        {
            return;
        }
        if (m_Warnings == nullptr)
        {
            m_Warnings =
                Ant::MakeUnique<std::vector<SceneLifecycleWarning>>();
        }
        m_Warnings->reserve(capacity);
    }

    void SceneLifecycleDiagnostics::Add(SceneLifecycleWarning warning) noexcept
    {
        if (m_Warnings == nullptr
            || m_Warnings->size() >= m_Warnings->capacity())
        {
            if (m_DroppedWarningCount < std::numeric_limits<std::size_t>::max())
            {
                ++m_DroppedWarningCount;
            }
            return;
        }

        try
        {
            m_Warnings->push_back(warning);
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
        return m_Warnings != nullptr
            ? *m_Warnings
            : GEmptyLifecycleWarnings;
    }

    std::size_t SceneLifecycleDiagnostics::GetDroppedWarningCount() const noexcept
    {
        return m_DroppedWarningCount;
    }
}
