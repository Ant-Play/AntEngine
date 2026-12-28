#include "EditorImGuiPanels.h"

#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorImGuiTrace.h"
#include "EditorSceneDialogs.h"
#include "EditorSceneModel.h"
#include "SceneComponent.h"
#include "SceneReflection.h"

#include <memory>
#include <string>
#include <string_view>
#include <unordered_set>

#if defined(_WIN32)
#include <imgui.h>
#endif

namespace Ant::Editor
{
    namespace
    {
#if defined(_WIN32)
        void DrawComponent(const Ant::Scene::ActorComponent& component, const Ant::Scene::SceneComponent* root)
        {
            const auto* node = Ant::Scene::TryGetSceneComponent(component);
            const bool hasChildren = node != nullptr && node->GetAttachChildCount() > 0;
            const std::string type = Ant::Scene::GetComponentReflectionTypeName(component);
            const std::string id = component.GetSceneObjectId().ToString();
            ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_SpanAvailWidth;
            if (!hasChildren) flags |= ImGuiTreeNodeFlags_Leaf | ImGuiTreeNodeFlags_NoTreePushOnOpen;
            const bool open = ImGui::TreeNodeEx(id.c_str(), flags, "%s%s",
                type.empty() ? "Unregistered component" : type.c_str(), node != nullptr && node == root ? " (root)" : "");
            ImGuiTrace::TraceLastItem("Scene Hierarchy", "ComponentText", type);
            if (open && hasChildren)
            {
                for (std::size_t i = 0; i < node->GetAttachChildCount(); ++i)
                {
                    if (const auto* child = node->GetAttachChild(i)) DrawComponent(*child, root);
                }
                ImGui::TreePop();
            }
        }
#endif
        class SceneHierarchyPanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            SceneHierarchyPanel(EditorContext& context, EditorSceneDialogs& dialogs)
                : m_Context(context)
                , m_Dialogs(dialogs)
            {
            }

            std::string_view GetName() const noexcept override
            {
                return "Scene Hierarchy";
            }

            void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
            {
                (void)context;
#if defined(_WIN32)
                if (ImGui::Begin("Scene Hierarchy"))
                {
                    EditorSceneDocument& doc = m_Context.GetDocument();
                    ImGui::BeginDisabled(m_Dialogs.IsBusy() || m_Context.IsPlaying());
                    if (ImGui::Button("Create actor")) m_Dialogs.Report(doc.CreateActor("Actor"));
                    const auto selected = doc.GetSelectedActorId();
                    ImGui::BeginDisabled(!selected.IsValid());
                    if (ImGui::Button("Duplicate")) m_Dialogs.Report(doc.DuplicateActors(doc.GetSelectedActorIds()));
                    ImGui::SameLine();
                    if (ImGui::Button("Delete")) m_Dialogs.Report(doc.DeleteActor(selected));
                    ImGui::EndDisabled();
                    ImGui::Separator();
                    m_Model.Refresh(m_Context.GetWorld());
                    const auto ids = doc.GetSelectedActorIds();
                    const std::unordered_set<Ant::Scene::SceneObjectId> selectedIds(ids.begin(), ids.end());
                    for (const EditorSceneRow& row : m_Model.GetRows())
                    {
                        const auto* actor = m_Context.GetWorld().ResolveActor(row.m_Handle);
                        if (actor == nullptr) continue;
                        const auto id = actor->GetSceneObjectId();
                        ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow | ImGuiTreeNodeFlags_SpanAvailWidth;
                        if (selectedIds.contains(id))
                            flags |= ImGuiTreeNodeFlags_Selected;
                        if (row.m_ComponentCount == 0) flags |= ImGuiTreeNodeFlags_Leaf;
                        const bool open = ImGui::TreeNodeEx(id.ToString().c_str(), flags, "%s", row.m_DisplayLabel.c_str());
                        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
                        {
                            if (ImGui::GetIO().KeyCtrl)
                                m_Context.GetSelection().ToggleSelectedActor(row.m_Handle);
                            else
                                m_Dialogs.Report(doc.SelectActor(id));
                        }
                        ImGuiTrace::TraceLastItem(
                            "Scene Hierarchy",
                            "ActorSelectable",
                            row.m_DisplayLabel);
                        if (open)
                        {
                            actor->ForEachComponent([actor](const Ant::Scene::ActorComponent& component)
                            {
                                const auto* node = Ant::Scene::TryGetSceneComponent(component);
                                if (node == nullptr || node->GetAttachParent() == nullptr)
                                    DrawComponent(component, actor->GetRootComponent());
                            });
                            ImGui::TreePop();
                        }
                    }
                    ImGui::EndDisabled();
                }
                ImGui::End();
#endif
            }

        private:
            EditorContext& m_Context;
            EditorSceneDialogs& m_Dialogs;
            EditorSceneModel m_Model;
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateSceneHierarchyPanel(EditorContext& context, EditorSceneDialogs& dialogs)
    {
        return Ant::MakeUnique<SceneHierarchyPanel>(context, dialogs);
    }
}
