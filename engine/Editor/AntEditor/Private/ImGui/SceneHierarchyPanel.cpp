#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorImGuiTrace.h"
#include "EditorSceneModel.h"
#include "EditorSelection.h"

#include <memory>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <imgui.h>
#endif

namespace Ant::Editor
{
    namespace
    {
        class SceneHierarchyPanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            explicit SceneHierarchyPanel(EditorContext& context)
                : m_Context(context)
            {
            }

            std::string_view GetName() const noexcept override
            {
                return "Scene Hierarchy";
            }

            void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
            {
                (void)context;
                m_Model.Refresh(m_Context.GetWorld());
#if defined(_WIN32)
                if (ImGui::Begin("Scene Hierarchy"))
                {
                    for (const EditorSceneRow& row : m_Model.GetRows())
                    {
                        const bool bSelected = m_Context.GetSelection().GetSelectedActor() == row.m_Handle;
                        const std::string label =
                            row.m_DisplayLabel + "##actor" + std::to_string(row.m_Handle.m_Index);
                        if (ImGui::Selectable(label.c_str(), bSelected))
                        {
                            m_Context.GetSelection().SetSelectedActor(row.m_Handle);
                        }
                        ImGuiTrace::TraceLastItem(
                            "Scene Hierarchy",
                            "ActorSelectable",
                            row.m_DisplayLabel);
                        if (row.m_ComponentCount > 0)
                        {
                            ImGui::TextDisabled("  %llu components",
                                static_cast<unsigned long long>(row.m_ComponentCount));
                            ImGuiTrace::TraceLastItem(
                                "Scene Hierarchy",
                                "ComponentText",
                                row.m_DisplayLabel);
                        }
                    }
                }
                ImGui::End();
#endif
            }

        private:
            EditorContext& m_Context;
            EditorSceneModel m_Model;
        };
    }

    std::unique_ptr<Ant::DebugUI::IDebugUIPanel> CreateSceneHierarchyPanel(EditorContext& context)
    {
        return std::make_unique<SceneHierarchyPanel>(context);
    }
}
