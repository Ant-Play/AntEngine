#include "EditorPanelRegistry.h"
#include "EditorAssetViewer.h"

#include "DebugUIPanel.h"
#include "DebugUISystem.h"
#include "ImGui/EditorImGuiPanels.h"
#include "ImGui/EditorSceneDialogs.h"

#include <utility>
#include <vector>

namespace Ant::Editor
{
    namespace
    {
        class LevelPanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            LevelPanel(EditorContext& context,Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> inner)
                :m_Context(context),m_Inner(std::move(inner)) {}
            std::string_view GetName() const noexcept override {return m_Inner->GetName();}
            void Draw(const Ant::DebugUI::DebugUIFrameContext& frame) override
            {
                if (!m_Context.IsInspectingAsset()) m_Inner->Draw(frame);
            }
        private:
            EditorContext& m_Context;
            Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> m_Inner;
        };

        // Preserve the individual diagnostic panels and their registrations,
        // but do not submit their docked windows until explicitly requested.
        class UtilityPanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            UtilityPanel(EditorSceneDialogs& dialogs,Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> panel)
                : m_Dialogs(dialogs),m_Panel(std::move(panel)) {}
            std::string_view GetName() const noexcept override { return m_Panel->GetName(); }
            void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
            {
                if (!m_Dialogs.m_Utility.empty()) m_Panel->Draw(context);
            }
        private:
            EditorSceneDialogs& m_Dialogs;
            Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> m_Panel;
        };
    }

    class EditorPanelRegistry::Impl final
    {
    public:
        explicit Impl(EditorContext& context, EditorWorkspaceStart start)
            : m_Context(context)
            , m_Dialogs(context)
        {
            m_Dialogs.SyncProjectTools();
            if (start.m_Layout) m_Dialogs.SetLayout(*start.m_Layout,false);
            m_Dialogs.m_FullViewport=start.m_Immersive;
            if(start.m_Layout || start.m_QuadView || start.m_Immersive) m_Dialogs.m_QuadView=start.m_QuadView;
            m_Dialogs.m_StartSection=start.m_Section;
            m_Dialogs.m_ShowLights=start.m_ShowLights;
            m_Dialogs.m_ContentDrawer=start.m_ContentDrawer;
            if(start.m_Layout || start.m_LightingPanel || start.m_QuadView)
                m_Dialogs.m_LightingPanel=start.m_LightingPanel;
            m_Dialogs.m_ReferenceRequest=std::move(start.m_References);
            m_Dialogs.m_ContentFilter=std::move(start.m_ContentFilter);
            m_Dialogs.m_ActorFilter=std::move(start.m_ActorFilter);
            m_Dialogs.m_QuickQuery=std::move(start.m_QuickQuery);
            m_Dialogs.m_FocusAssetSearch=start.m_ContentDrawer;
            m_Dialogs.m_FocusActor=start.m_FrameSelection;
            if(start.m_ContentDrawer || start.m_FrameSelection) m_Dialogs.m_FocusPanel.clear();
            m_Dialogs.m_InitialProjection=start.m_Projection;
            m_Dialogs.m_InitialGrid=start.m_Grid;
            m_Dialogs.m_StartPilot=start.m_PilotFormat;
            m_Dialogs.m_PackagePanel=start.m_PackagePanel;
            if(start.m_Preferences)
            {
                m_Dialogs.m_ShowPreferences=true;
                m_Dialogs.m_PreferencePage=*start.m_Preferences;
            }
            if(start.m_MotionPath)
            {
                const auto& tracks=m_Context.Timeline().Data().m_Tracks;
                for(std::size_t i=0;i<tracks.size();++i)
                    if(tracks[i].m_Actor==m_Context.GetDocument().GetSelectedActorId())
                        m_Dialogs.m_SequenceRow=static_cast<int>(i);
                m_Dialogs.m_MotionPath=m_Dialogs.m_FramePath=true;
            }
            if(!start.m_StampTool.empty()) m_Dialogs.ArmPlacement(std::move(start.m_StampTool));
            if(!start.m_PaintAsset.empty())
            {
                auto chosen=Asset::AssetReference::Parse(start.m_PaintAsset);
                if(chosen) m_Dialogs.Paint(chosen.GetValue());
                else m_Dialogs.Report(Status::Failure(chosen.GetError()));
            }
        }

        void Register(Ant::DebugUI::DebugUISystem& debugUI)
        {
            if (m_bRegistered)
            {
                return;
            }

            m_Panels.push_back(CreateEditorDockspacePanel(m_Context, m_Dialogs));
            m_Panels.push_back(CreateEditorViewportPanel(m_Context, m_Dialogs));
            m_Panels.push_back(CreateSceneHierarchyPanel(m_Context, m_Dialogs));
            m_Panels.push_back(CreateInspectorPanel(m_Context, m_Dialogs));
            m_Panels.push_back(CreateAssetBrowserPanel(m_Context, m_Dialogs));
            m_Panels.push_back(Ant::MakeUnique<UtilityPanel>(m_Dialogs,CreateLogCategoryPanel(m_Context)));
            m_Panels.push_back(Ant::MakeUnique<UtilityPanel>(m_Dialogs,CreateLogConsolePanel(m_Context)));
            m_Panels.push_back(Ant::MakeUnique<UtilityPanel>(m_Dialogs,CreateEnsurePanel(m_Context)));
            m_Panels.push_back(Ant::MakeUnique<UtilityPanel>(m_Dialogs,CreateDiagnosticsReportPanel(m_Context)));

            for (auto& panel:m_Panels)
                panel=Ant::MakeUnique<LevelPanel>(m_Context,std::move(panel));
            m_Panels.push_back(CreateEditorAssetPanel(m_Context,m_Dialogs));

            int priority = 0;
            for (const Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel>& panel : m_Panels)
            {
                if (panel != nullptr)
                {
                    m_Handles.push_back(debugUI.RegisterPanel(*panel, priority++));
                }
            }

            m_bRegistered = true;
            m_Dialogs.OfferRecovery();
        }

        void Unregister(Ant::DebugUI::DebugUISystem& debugUI)
        {
            for (Ant::DebugUI::DebugUIPanelHandle handle : m_Handles)
            {
                const bool bUnregistered = debugUI.UnregisterPanel(handle);
                (void)bUnregistered;
            }

            m_Handles.clear();
            m_Panels.clear();
            m_bRegistered = false;
        }

        bool IsRegistered() const noexcept
        {
            return m_bRegistered;
        }

        bool SoloSelectedLight()
        {
            auto& mix=m_Dialogs.m_Lights;
            mix.Refresh(m_Context);
            const auto selected=m_Context.GetDocument().GetSelectedActorId();
            for(std::size_t i=0;i<mix.Rows().size();++i)
            {
                const auto& row=mix.Rows()[i];
                if(row.m_Actor!=selected || !row.m_Enabled) continue;
                if(mix.Solo()!=i) mix.ToggleSolo(i);
                m_Dialogs.m_ActiveLight=row.m_Component;
                return true;
            }
            return false;
        }

        Ant::SharedPtr<const Render::SceneLightPreview> LightPreview()
        {
            if(std::exchange(m_Dialogs.m_BypassLights,false) || !m_Dialogs.m_LightingPanel || !m_Dialogs.m_ShowLights || m_Context.Timeline().Viewing() ||
               m_Context.IsPlaying() || m_Context.IsInspectingAsset()) return {};
            m_Dialogs.m_Lights.Refresh(m_Context);
            return m_Dialogs.m_Lights.Preview(m_Context);
        }

        bool BeginClosePrompt()
        {
            if (!m_bRegistered || m_Dialogs.IsBusy())
            {
                return false;
            }
            if(m_Context.IsInspectingAsset())
            {
                m_Context.AssetViewer().RequestClose();
                m_WaitingForAsset=true;
                return true;
            }
            m_Dialogs.Request(EditorSceneDialogs::Intent::Close);
            return true;
        }

        std::optional<bool> TakeCloseDecision() noexcept
        {
            if(m_WaitingForAsset)
            {
                if(m_Context.AssetViewer().IsNavigating()) return std::nullopt;
                m_WaitingForAsset=false;
                if(m_Context.IsInspectingAsset()) return false;
                m_Dialogs.Request(EditorSceneDialogs::Intent::Close);
            }
            return m_Dialogs.TakeCloseDecision();
        }
        bool RequestScenePlay(EditorScenePlayAction action) { return m_Dialogs.RequestScenePlay(action); }
        std::optional<EditorScenePlayRequest> TakeScenePlayRequest() noexcept
        {
            return m_Dialogs.TakeScenePlayRequest();
        }
        bool TakeScenePlayCancel() noexcept { return m_Dialogs.TakeScenePlayCancel(); }
        const EditorScenePlayStatus& GetScenePlayStatus() const noexcept { return m_Dialogs.GetScenePlayStatus(); }
        void SetScenePlayStatus(EditorScenePlayStatus status) { m_Dialogs.SetScenePlayStatus(std::move(status)); }

    private:
        EditorContext& m_Context;
        EditorSceneDialogs m_Dialogs;
        std::vector<Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel>> m_Panels;
        std::vector<Ant::DebugUI::DebugUIPanelHandle> m_Handles;
        bool m_bRegistered = false;
        bool m_WaitingForAsset=false;
    };

    EditorPanelRegistry::EditorPanelRegistry(EditorContext& context, EditorWorkspaceStart start)
        : m_Impl(Ant::MakeUnique<Impl>(context,start))
    {
    }

    EditorPanelRegistry::~EditorPanelRegistry() = default;

    void EditorPanelRegistry::Register(Ant::DebugUI::DebugUISystem& debugUI)
    {
        m_Impl->Register(debugUI);
    }

    void EditorPanelRegistry::Unregister(Ant::DebugUI::DebugUISystem& debugUI)
    {
        m_Impl->Unregister(debugUI);
    }

    bool EditorPanelRegistry::IsRegistered() const noexcept
    {
        return m_Impl->IsRegistered();
    }

    Ant::SharedPtr<const Render::SceneLightPreview> EditorPanelRegistry::LightPreview()
    {
        return m_Impl->LightPreview();
    }

    bool EditorPanelRegistry::SoloSelectedLight()
    {
        return m_Impl->SoloSelectedLight();
    }

    bool EditorPanelRegistry::BeginClosePrompt()
    {
        return m_Impl->BeginClosePrompt();
    }

    std::optional<bool> EditorPanelRegistry::TakeCloseDecision() noexcept
    {
        return m_Impl->TakeCloseDecision();
    }

    bool EditorPanelRegistry::RequestScenePlay(EditorScenePlayAction action)
    {
        return m_Impl->RequestScenePlay(action);
    }

    std::optional<EditorScenePlayRequest> EditorPanelRegistry::TakeScenePlayRequest() noexcept
    {
        return m_Impl->TakeScenePlayRequest();
    }

    bool EditorPanelRegistry::TakeScenePlayCancel() noexcept
    {
        return m_Impl->TakeScenePlayCancel();
    }

    const EditorScenePlayStatus& EditorPanelRegistry::GetScenePlayStatus() const noexcept
    {
        return m_Impl->GetScenePlayStatus();
    }

    void EditorPanelRegistry::SetScenePlayStatus(EditorScenePlayStatus status)
    {
        m_Impl->SetScenePlayStatus(std::move(status));
    }
}
