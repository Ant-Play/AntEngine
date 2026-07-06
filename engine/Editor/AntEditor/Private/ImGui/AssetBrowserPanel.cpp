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
                    if (ImGui::Button("Refresh"))
                    {
                        m_Context.GetAssetBrowserModel().Refresh();
                    }

                    const std::vector<EditorAssetEntry>& entries =
                        m_Context.GetAssetBrowserModel().GetEntries();
                    for (const EditorAssetEntry& entry : entries)
                    {
                        ImGui::Text("%s", entry.m_DisplayName.c_str());
                        ImGuiTrace::TraceLastItem(
                            "Asset Browser",
                            "AssetText",
                            entry.m_DisplayName);
                        ImGui::SameLine();
                        const std::string buttonLabel = "Load##" + entry.m_Path.string();
                        if (ImGui::Button(buttonLabel.c_str()))
                        {
                            EditorAssetLoadResult loadResult =
                                m_Context.GetAssetBrowserModel().LoadMesh(entry);
                            if (loadResult.m_bSuccess && loadResult.m_StaticMesh != nullptr)
                            {
                                const std::string actorName = entry.m_Path.stem().string();
                                const Ant::Scene::ActorHandle actorHandle =
                                    m_Context.GetWorld().SpawnActor(actorName);
                                if (Ant::Scene::Actor* actor =
                                        m_Context.GetWorld().ResolveActor(actorHandle))
                                {
                                    Ant::Scene::StaticMeshComponent& mesh =
                                        actor->AddComponent<Ant::Scene::StaticMeshComponent>();
                                    mesh.SetStaticMesh(loadResult.m_StaticMesh);
                                    actor->SetRootComponent(&mesh);
                                    m_Context.GetSelection().SetSelectedActor(actorHandle);
                                }
                            }
                        }
                    }
                }
                ImGui::End();
#endif
            }

        private:
            EditorContext& m_Context;
        };
    }

    std::unique_ptr<Ant::DebugUI::IDebugUIPanel> CreateAssetBrowserPanel(EditorContext& context)
    {
        return std::make_unique<AssetBrowserPanel>(context);
    }
}
