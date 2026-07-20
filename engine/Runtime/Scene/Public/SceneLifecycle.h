#pragma once

#include "ActorHandle.h"

#include <cstddef>
#include <vector>

namespace Ant::Scene
{
    enum class WorldLifecycleMode
    {
        Immediate,
        Deferred,
    };

    enum class SceneLifecycleStage
    {
        ActorBeginPlay,
        ActorEndPlay,
        ComponentRegister,
        ComponentUnregister,
        ComponentBeginPlay,
        ComponentEndPlay,
    };

    struct SceneLifecycleWarning
    {
        SceneLifecycleStage m_Stage = SceneLifecycleStage::ActorBeginPlay;
        ActorHandle m_ActorHandle;
        ComponentHandle m_ComponentHandle;
    };

    class SceneLifecycleDiagnostics final
    {
    public:
        void Reserve(std::size_t capacity);
        void Add(SceneLifecycleWarning warning) noexcept;

        [[nodiscard]] const std::vector<SceneLifecycleWarning>& GetWarnings() const noexcept;
        [[nodiscard]] std::size_t GetDroppedWarningCount() const noexcept;

    private:
        std::vector<SceneLifecycleWarning> m_Warnings;
        std::size_t m_DroppedWarningCount = 0;
    };
}
