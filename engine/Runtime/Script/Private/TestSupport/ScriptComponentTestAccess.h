#pragma once

#include "ScriptComponent.h"

namespace Ant::Script
{
    // Runtime-private inspection used only to prove that the canonical
    // detached ScriptComponent factory has no lifecycle or service residue.
    class ScriptComponentTestAccess final
    {
    public:
        [[nodiscard]] static bool IsCanonicalDetachedState(
            const ScriptComponent& component) noexcept
        {
            return component.m_Registry == nullptr
                && component.m_Backend.Get() == nullptr
                && component.m_Diagnostics.GetRecords().empty()
                && !component.m_bCreated
                && !component.m_bBegunPlay;
        }
    };
}
