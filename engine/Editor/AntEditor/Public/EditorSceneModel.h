#pragma once

#include "ActorHandle.h"

#include <cstddef>
#include <string>
#include <vector>

namespace Ant::Scene
{
    class World;
}

namespace Ant::Editor
{
    struct EditorSceneRow
    {
        Ant::Scene::ActorHandle m_Handle;
        std::string m_DisplayLabel;
        std::size_t m_ComponentCount = 0;
        bool m_bActive = false;
        bool m_bValid = false;
    };

    class EditorSceneModel final
    {
    public:
        void Refresh(const Ant::Scene::World& world);
        void Clear();
        [[nodiscard]] const std::vector<EditorSceneRow>& GetRows() const noexcept;

    private:
        std::vector<EditorSceneRow> m_Rows;
    };
}
