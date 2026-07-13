#include "EditorImGuiPanels.h"

#include "Actor.h"
#include "DebugUIPanel.h"
#include "EditorAssetBrowserModel.h"
#include "EditorContext.h"
#include "EditorImGuiTrace.h"
#include "StaticMeshComponent.h"
#include "World.h"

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
        class AssetBrowserPanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            explicit AssetBrowserPanel(EditorContext& context)
                : m_Context(context)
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
                    if (ImGui::Button("Rescan"))
                    {
                        const EditorProjectOpenResult rescanResult = m_Context.RescanProject();
                        (void)rescanResult;
                    }
                    ImGui::SameLine();
                    ImGui::Text("Diagnostics: %zu", m_Context.GetAssetBrowserModel().GetDiagnosticsCount());

                    const std::vector<EditorAssetEntry>& entries =
                        m_Context.GetAssetBrowserModel().GetEntries();
                    bool bRefreshAfterLoad = false;
                    for (const EditorAssetEntry& entry : entries)
                    {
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
                        const std::string buttonLabel =
                            "Load " + std::string(Ant::Asset::AssetTypeToString(entry.m_Type)) +
                            "##" + entry.m_Path.string();
                        if (ImGui::Button(buttonLabel.c_str()))
                        {
                            EditorAssetLoadResult loadResult;
                            if (entry.m_Type == Ant::Asset::AssetType::Scene)
                            {
                                loadResult = m_Context.LoadSceneAsset(entry);
                            }
                            else
                            {
                                loadResult = m_Context.GetAssetBrowserModel().LoadAsset(entry);
                            }
                            bRefreshAfterLoad = bRefreshAfterLoad || loadResult.m_bSuccess;
                            if (loadResult.m_bSuccess && loadResult.m_Type == Ant::Asset::AssetType::StaticMesh)
                            {
                                const std::string actorName = entry.m_Path.stem().string();
                                const Ant::Scene::ActorHandle actorHandle =
                                    m_Context.GetWorld().SpawnActor(actorName);
                                if (Ant::Scene::Actor* actor =
                                        m_Context.GetWorld().ResolveActor(actorHandle))
                                {
                                    Ant::Scene::StaticMeshComponent& mesh =
                                        actor->AddComponent<Ant::Scene::StaticMeshComponent>();
                                    mesh.SetStaticMeshReference(
                                        m_Context.GetAssetManager().GetAssetReference(
                                            loadResult.m_Handle));
                                    mesh.SetLoadedStaticMeshHandle(loadResult.m_Handle);
                                    actor->SetRootComponent(&mesh);
                                    m_Context.GetSelection().SetSelectedActor(actorHandle);
                                }
                            }
                        }
                    }
                    if (bRefreshAfterLoad)
                    {
                        m_Context.GetAssetBrowserModel().Refresh();
                    }
                }
                ImGui::End();
#endif
            }

        private:
            EditorContext& m_Context;
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateAssetBrowserPanel(EditorContext& context)
    {
        return Ant::MakeUnique<AssetBrowserPanel>(context);
    }
}
