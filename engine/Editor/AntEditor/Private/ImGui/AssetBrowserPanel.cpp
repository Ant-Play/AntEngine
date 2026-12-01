#include "EditorImGuiPanels.h"

#include "Actor.h"
#include "DebugUIPanel.h"
#include "EditorAssetBrowserModel.h"
#include "EditorContext.h"
#include "EditorImGuiTrace.h"
#include "EditorSceneDialogs.h"
#include "StaticMeshComponent.h"
#include "World.h"

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#if defined(_WIN32)
#include <imgui.h>
#endif

namespace Ant::Editor
{
    namespace
    {
        class AssetBrowserPanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            AssetBrowserPanel(EditorContext& context, EditorSceneDialogs& dialogs)
                : m_Context(context)
                , m_Dialogs(dialogs)
            {
            }

            std::string_view GetName() const noexcept override
            {
                return "Asset Browser";
            }

            void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
            {
                (void)context;
#if defined(_WIN32)
                if (ImGui::Begin("Asset Browser"))
                {
                    ImGui::BeginDisabled(m_Dialogs.IsBusy());
                    if (ImGui::Button("Rescan"))
                    {
                        const EditorProjectOpenResult rescanResult = m_Context.RescanProject();
                        if (!rescanResult.IsValid())
                            m_Dialogs.Report(Ant::Status::Failure(rescanResult.GetErrorMessage()));
                    }
                    ImGui::SameLine();
                    ImGui::Text("Diagnostics: %zu", m_Context.GetAssetBrowserModel().GetDiagnosticsCount());

                    const std::vector<EditorAssetEntry>& entries =
                        m_Context.GetAssetBrowserModel().GetEntries();
                    std::optional<EditorAssetEntry> chosen;
                    Ant::Scene::SceneObjectId assignTo;
                    const auto* selected = m_Context.GetWorld().GetSceneObjectRegistry().ResolveActor(
                        m_Context.GetDocument().GetSelectedActorId()).m_Actor;
                    for (const EditorAssetEntry& entry : entries)
                    {
                        ImGui::PushID(entry.m_AssetPathText.c_str());
                        ImGui::Separator();
                        ImGui::Text("%s", entry.m_DisplayName.c_str());
                        ImGuiTrace::TraceLastItem(
                            "Asset Browser",
                            "AssetText",
                            entry.m_DisplayName);
                        ImGui::Text("Path: %s", entry.m_AssetPathText.c_str());
                        ImGui::Text("Type: %s", Ant::Asset::AssetTypeToString(entry.m_Type));
                        ImGui::Text("Id: %s", entry.m_IdText.empty() ? "<none>" : entry.m_IdText.c_str());
                        ImGui::Text(
                            "State: %s%s",
                            entry.m_bLoaded ? "Loaded" : "Not loaded",
                            entry.m_bHasWarning ? " / Warning" : "");
                        if (!entry.m_Data.m_SourceContentError.empty())
                            ImGui::TextWrapped("%s", entry.m_Data.m_SourceContentError.c_str());
                        using Ant::Asset::AssetType;
                        const bool mesh = entry.m_Type == AssetType::StaticMesh;
                        const bool scene = entry.m_Type == AssetType::Scene;
                        const bool prefab = entry.m_Type == AssetType::Prefab;
                        ImGui::BeginDisabled(!mesh && !scene && !prefab && entry.m_bLoaded);
                        if (ImGui::Button(mesh ? "Create mesh actor" : scene ? "Open scene" :
                                          prefab ? "Place prefab" : "Load asset"))
                            chosen = entry;
                        ImGui::EndDisabled();
                        if (selected && (mesh || entry.m_Type == AssetType::Material) &&
                            ImGui::BeginCombo("Assign to component", "Choose mesh component"))
                        {
                            selected->ForEachComponent([&](const Ant::Scene::ActorComponent& component)
                            {
                                if (dynamic_cast<const Ant::Scene::StaticMeshComponent*>(&component) == nullptr) return;
                                const auto id = component.GetSceneObjectId();
                                const std::string label = selected->GetDebugLabel() + " / " + id.ToString();
                                if (ImGui::Selectable(label.c_str()))
                                {
                                    chosen = entry;
                                    assignTo = id;
                                }
                            });
                            ImGui::EndCombo();
                        }
                        ImGui::PopID();
                    }
                    if (chosen) Activate(*chosen, assignTo);
                    ImGui::EndDisabled();
                }
                ImGui::End();
#endif
            }

        private:
            void Activate(const EditorAssetEntry& entry, Ant::Scene::SceneObjectId assignTo)
            {
                if (entry.m_Type == Ant::Asset::AssetType::Scene)
                {
                    m_Dialogs.Open(entry.m_Path);
                    return;
                }
                const auto reference = Ant::Asset::AssetReference::FromIdAndPath(
                    entry.m_Data.m_Id, entry.m_Data.m_Path, entry.m_Type);
                if (assignTo.IsValid())
                {
                    m_Dialogs.Report(m_Context.GetDocument().SetProperty(assignTo,
                        entry.m_Type == Ant::Asset::AssetType::StaticMesh ? "StaticMesh" : "Material",
                        Ant::Reflection::PropertyValue::FromAssetReference(reference.ToSerializedString())));
                }
                else if (entry.m_Type == Ant::Asset::AssetType::StaticMesh)
                {
                    m_Dialogs.Report(m_Context.GetDocument().CreateMeshActor(reference));
                }
                else if (entry.m_Type == Ant::Asset::AssetType::Prefab)
                {
                    m_Dialogs.Report(m_Context.GetDocument().PlacePrefab(reference));
                }
                else
                {
                    const auto load = m_Context.GetAssetBrowserModel().PreviewAsset(entry);
                    if (!load.m_bSuccess) m_Dialogs.Report(Ant::Status::Failure(load.m_ErrorMessage));
                }
                m_Context.GetAssetBrowserModel().Refresh();
            }

            EditorContext& m_Context;
            EditorSceneDialogs& m_Dialogs;
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateAssetBrowserPanel(EditorContext& context, EditorSceneDialogs& dialogs)
    {
        return Ant::MakeUnique<AssetBrowserPanel>(context, dialogs);
    }
}
