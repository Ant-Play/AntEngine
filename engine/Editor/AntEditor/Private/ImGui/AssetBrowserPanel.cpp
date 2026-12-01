#include "EditorImGuiPanels.h"

#include "Actor.h"
#include "ContentImport.h"
#include "DebugUIPanel.h"
#include "EditorAssetBrowserModel.h"
#include "EditorContext.h"
#include "EditorImGuiTrace.h"
#include "EditorSceneDialogs.h"
#include "StaticMeshComponent.h"
#include "World.h"

#include <memory>
#include <array>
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
                    ImGui::BeginDisabled(m_Dialogs.IsBusy() || m_Context.IsPlaying());
                    if (ImGui::Button("Rescan"))
                    {
                        const EditorProjectOpenResult rescanResult = m_Context.RescanProject();
                        if (!rescanResult.IsValid())
                            m_Dialogs.Report(Ant::Status::Failure(rescanResult.GetErrorMessage()));
                    }
                    ImGui::SameLine();
                    if (ImGui::Button("Import..."))
                    {
                        m_Source.fill('\0');
                        m_Destination.fill('\0');
                        m_Mapping.fill('\0');
                        m_LinearTexture = false;
                        ImGui::OpenPopup("Import Content");
                    }
                    DrawImport();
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
                        if (entry.m_Type == Ant::Asset::AssetType::Material &&
                            ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID))
                        {
                            const auto reference = Ant::Asset::AssetReference::FromIdAndPath(
                                entry.m_Data.m_Id, entry.m_Data.m_Path, entry.m_Type).ToSerializedString();
                            ImGui::SetDragDropPayload("ANT_MATERIAL", reference.c_str(), reference.size() + 1);
                            ImGui::TextUnformatted(entry.m_DisplayName.c_str());
                            ImGui::EndDragDropSource();
                        }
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
#if defined(_WIN32)
            static std::filesystem::path PathFromInput(const auto& input)
            {
                return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(input.data())));
            }

            void DrawImport()
            {
                if (!ImGui::BeginPopupModal("Import Content", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
                ImGui::InputText("glTF, GLB, or PNG", m_Source.data(), m_Source.size());
                ImGui::InputText("Project content directory", m_Destination.data(), m_Destination.size());
                ImGui::InputText("Identity mapping (optional)", m_Mapping.data(), m_Mapping.size());
                ImGui::Checkbox("Linear PNG", &m_LinearTexture);
                ImGui::BeginDisabled(m_Source.front() == '\0' || m_Destination.front() == '\0');
                if (ImGui::Button("Import"))
                {
                    const auto status = ImportContent();
                    ImGui::CloseCurrentPopup();
                    m_Dialogs.Report(status);
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button("Cancel")) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            Ant::Status ImportContent()
            {
                const auto& project = m_Context.GetProjectContext();
                auto destination = PathFromInput(m_Destination);
                if (destination.is_relative()) destination = project.GetProjectRoot() / destination;
                destination = Ant::Project::NormalizeProjectPath(destination);
                const auto logical = project.MakeAssetPath(destination);
                if (!logical.IsValid())
                    return Ant::Status::Failure(logical.GetErrorMessage());
                const auto imported = Ant::ContentImport::Import({PathFromInput(m_Source), std::move(destination),
                    PathFromInput(m_Mapping), m_LinearTexture, logical.m_Path.ToString()});
                if (!imported.m_bPublished)
                    return Ant::Status::Failure(imported.m_ErrorMessage);
                const auto rescanned = m_Context.RescanProject();
                return rescanned.IsValid() ? Ant::Status::Success() :
                    Ant::Status::Failure("content was imported; project rescan failed: " + rescanned.GetErrorMessage());
            }

            std::array<char, 1024> m_Source{}, m_Destination{}, m_Mapping{};
            bool m_LinearTexture = false;
#endif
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
