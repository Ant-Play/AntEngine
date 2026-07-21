#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorImGuiTrace.h"
#include "EditorInspectorModel.h"
#include "EditorSelection.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string_view>

#if defined(_WIN32)
#include <imgui.h>
#endif

namespace Ant::Editor
{
    namespace
    {
        class InspectorPanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            explicit InspectorPanel(EditorContext& context)
                : m_Context(context)
                , m_Model(context.GetTypeRegistry())
            {
            }

            std::string_view GetName() const noexcept override
            {
                return "Inspector";
            }

            void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
            {
                (void)context;
                const EditorInspectorSnapshot snapshot =
                    m_Model.BuildSnapshot(m_Context.GetWorld(), m_Context.GetSelection());
#if defined(_WIN32)
                if (ImGui::Begin("Inspector"))
                {
                    if (!snapshot.m_bHasActor)
                    {
                        ImGui::TextUnformatted("No selection");
                    }
                    else
                    {
                        char label[128]{};
                        std::snprintf(label, sizeof(label), "%s", snapshot.m_DisplayLabel.c_str());
                        if (ImGui::InputText("Label", label, sizeof(label)))
                        {
                            const bool bUpdated = m_Model.SetSelectedActorLabel(
                                m_Context.GetWorld(),
                                m_Context.GetSelection(),
                                label);
                            (void)bUpdated;
                        }
                        ImGuiTrace::TraceLastItem("Inspector", "LabelInput", "Label");

                        const Ant::Math::Vector3 location = snapshot.m_LocalTransform.GetLocation();
                        float position[3] = {
                            static_cast<float>(location.X()),
                            static_cast<float>(location.Y()),
                            static_cast<float>(location.Z()),
                        };
                        if (ImGui::InputFloat3("Location", position))
                        {
                            Ant::Math::Transform transform = snapshot.m_LocalTransform;
                            transform.SetLocation(Ant::Math::Vector3(position[0], position[1], position[2]));
                            const bool bUpdated = m_Model.SetSelectedActorTransform(
                                m_Context.GetWorld(),
                                m_Context.GetSelection(),
                                transform);
                            (void)bUpdated;
                        }

                        ImGui::Separator();
                        for (const EditorInspectorComponentRow& component : snapshot.m_Components)
                        {
                            ImGui::Text("%s", component.m_DisplayName.c_str());
                            if (!component.m_Diagnostics.empty())
                            {
                                ImGui::TextDisabled(
                                    "%s",
                                    component.m_Diagnostics.c_str());
                            }
                        }
                    }
                }
                ImGui::End();
#endif
            }

        private:
            EditorContext& m_Context;
            EditorInspectorModel m_Model;
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateInspectorPanel(EditorContext& context)
    {
        return Ant::MakeUnique<InspectorPanel>(context);
    }
}
