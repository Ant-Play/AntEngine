#pragma once

#include "EditorContext.h"
#include "EditorPanelRegistry.h"
#include "EditorBindings.h"
#include "EditorCameraPilot.h"
#include "EditorLightMixer.h"
#include "EditorSceneDocument.h"

#include <filesystem>
#include <future>
#include <chrono>
#include <optional>
#include <string>
#include <utility>
#include <set>
#include <array>

namespace Ant::Editor
{
    class EditorSceneDialogs final
    {
    public:
        // Shared workspace actions. Panels consume requests when it is their turn to draw.
        unsigned int m_DockId=0;
        bool m_FullViewport = false;
        bool m_QuadView = false,m_StartSection=false;
        std::optional<EditorProjection> m_InitialProjection;
        std::optional<bool> m_InitialGrid;
        std::optional<unsigned> m_StartPilot;
        std::optional<EditorCameraPilot> m_Pilot;
        enum class PilotAction { None, Apply, Reset, Cancel };
        PilotAction m_PilotAction=PilotAction::None;
        std::vector<Ant::Guid> m_TabOrder;
        void ToggleImmersive()
        {
            m_FullViewport=!m_FullViewport;
            m_ContentDrawer=false;
            m_FocusAssetSearch=false;
        }
        bool m_FocusActor = false;
        bool m_LightingPanel=false,m_ShowLights=false,m_BypassLights=false;
        EditorLightMixer m_Lights;
        std::optional<Scene::SceneObjectId> m_ActiveLight;
        std::array<char,128> m_LightFilter{};
        std::string m_LightStatus;
        bool m_LightError=false;
        int m_SequenceRow=0,m_CurveChannel=0;
        bool m_EditSequencePose=false;
        bool m_MotionPath=false, m_FramePath=false;
        bool m_ShowProjectSettings=false,m_ShowPlayer=false,m_ShowPreferences=false;
        bool m_PackagePanel=false,m_PackageDefault=true;
        EditorBindings m_Bindings;
        EditorAction m_BindingEdit=EditorAction::Count;
        int m_PreferencePage=0;
        std::array<char,96> m_KeyboardSearch{};
        std::string m_BindingIssue;
        std::string m_ProjectError;
        struct LightingSave
        {
            std::array<char,81> m_Name{};
            bool m_Default=false, m_Replace=false, m_Quality=false;
            std::string m_Reason;
        } m_LightingSave;
        void ToggleLighting()
        {
            m_FullViewport=false;
            m_LightingPanel=!m_LightingPanel;
            m_ContentDrawer=false;
            m_FocusPanel="Inspector";
        }
        bool m_FocusAssetSearch = false;
        bool m_FocusActorSearch = false;
        bool m_RenameSelected = false;
        static constexpr float ToolbarHeight=50.f;
        static constexpr float StatusHeight=30.f;
        // Layout choices are independent of the temporary drawers and F11.
        bool m_ShowPlace=false;
        bool m_PinContent=false;
        std::string m_Utility;
        std::string m_FocusPanel;
        [[nodiscard]] EditorLayout Layout() const noexcept
        {
            if (m_ShowPlace) return m_PinContent ? EditorLayout::Build : EditorLayout::Placement;
            return m_PinContent ? EditorLayout::Content : EditorLayout::Level;
        }
        void SetLayout(EditorLayout layout, bool remember=true)
        {
            m_FullViewport=false;
            m_LightingPanel=false;
            StopPlacement();
            m_ShowPlace=layout==EditorLayout::Build || layout==EditorLayout::Placement;
            m_PinContent=layout==EditorLayout::Build || layout==EditorLayout::Content;
            m_ContentDrawer=m_FocusAssetSearch=false;
            m_Utility.clear();
            m_FocusPanel=m_PinContent?"Asset Browser":"Viewport";
            if (remember) QueueProjectTools();
        }
        void SetPlace(bool show)
        {
            if(!show) StopPlacement();
            m_ShowPlace=show;
            m_FullViewport=false;
            QueueProjectTools();
        }
        void PinContent(bool pin)
        {
            SetLayout(pin ? (m_ShowPlace ? EditorLayout::Build : EditorLayout::Content)
                          : (m_ShowPlace ? EditorLayout::Placement : EditorLayout::Level));
        }
        void ToggleUtility(std::string_view name)
        {
            m_ContentDrawer=m_FullViewport=m_FocusAssetSearch=false;
            if (m_Utility==name) m_Utility.clear();
            else m_Utility=name;
            m_FocusPanel=m_Utility.empty() ? "Viewport" : m_Utility;
        }
        int m_PlaceCategory=0;
        std::string m_PlaceRequest,m_StampTool;
        bool m_RepeatPlacement=false;
        Ant::Guid m_StampScene;
        void ArmPlacement(std::string name)
        {
            m_PlaceRequest.clear();
            m_Painting=m_QuadView=m_LightingPanel=m_FullViewport=false;
            m_ShowPlace=m_RepeatPlacement=true;
            m_StampTool=std::move(name);
            m_StampScene=m_Context.GetDocument().GetSceneId();
            m_FocusPanel="Viewport";
        }
        void StopPlacement()
        {
            m_StampTool.clear();
            m_RepeatPlacement=false;
        }
        std::set<std::string> m_PlaceFavorites;
        std::vector<std::string> m_RecentTools;
        std::array<char,128> m_PlaceFilter{};
        bool m_AlignSurface=false;
        bool m_ShowBounds=true;
        bool m_ContentDrawer=false;
        std::string m_RevealAsset,m_ReferenceRequest;
        void RevealAsset(std::string path)
        {
            if (path.empty()) return;
            m_RevealAsset=std::move(path);
            m_ContentDrawer=true;
            m_FocusAssetSearch=false;
            m_FocusPanel.clear();
        }
        bool m_PlaceGrid=false;
        bool m_ShowSources=true;
        struct ContentView
        {
            int tile=126,sort=0;
            bool grid=true,labels=true,info=true;
            bool operator==(const ContentView&) const = default;
        } m_ContentView;
        bool m_RequestFolder=false;
        float m_CameraSpeed=5.f;
        std::set<std::string> m_AssetFavorites,m_PropertyFavorites;
        std::map<std::string,std::set<std::string>> m_Collections;
        std::map<std::string,std::string> m_SavedSearches;
        std::string m_ContentFilter,m_ActorFilter,m_QuickQuery;
        Asset::AssetReference m_PaintMaterial;
        bool m_Painting=false;
        void Paint(Asset::AssetReference material)
        {
            m_PaintMaterial=std::move(material);
            m_Painting=true;
            m_ContentDrawer=m_LightingPanel=m_QuadView=false;
            m_Context.Timeline().Close();
            m_FocusPanel="Viewport";
        }
        struct ViewOptions
        {
            int translation=1,rotation=1,speed=500;
            bool local=false,snap=false,grid=false,icons=false,axes=true,bounds=false;
            int gridOpacity=100;
            bool operator==(const ViewOptions&) const = default;
        };
        struct Preset
        {
            EditorLayout layout=EditorLayout::Level;
            bool four=false,light=false,sidebarLeft=false;
            // Integer thousandths of the dock area, independent of monitor pixels.
            int side=0,inspector=550,content=0;
            ViewOptions view;
            std::vector<std::string> tabs;
        };
        std::map<std::string,Preset> m_Presets;
        std::string m_StartupPreset,m_PreferenceDigest;
        ViewOptions m_ViewOptions;
        std::optional<ViewOptions> m_RestoreView;
        std::optional<Preset> m_RebuildLayout;
        bool m_SidebarLeft=false;
        [[nodiscard]] Preset CapturePreset() const;
        [[nodiscard]] Status StorePreset(std::string name,Preset state,bool overwrite=false);
        [[nodiscard]] Status RestorePreset(const std::string& name);
        [[nodiscard]] Status DeletePreset(const std::string& name);
        enum class SelectionOp { Replace, Add, Subtract };
        using ActorList=std::vector<Scene::SceneObjectId>;
        using ActorSets=std::map<std::string,ActorList>;
        std::map<std::string,ActorSets> m_Selections;
        [[nodiscard]] const ActorSets& Selections() const;
        [[nodiscard]] Status SaveSelection(std::string name,bool replace=false);
        [[nodiscard]] Status DeleteSelection(const std::string& name);
        [[nodiscard]] Status RecallSelection(const std::string& name,SelectionOp op);
        std::map<std::string,std::set<std::string>> m_FoldedByLevel;
        std::size_t m_SaveCount=0;
        std::string m_Notification;
        std::filesystem::path m_PreferencePath;
        std::string m_PreferenceProblem;
        void SyncProjectTools();
        void SaveProjectTools();
        void QueueProjectTools();
        void FlushProjectTools();
        [[nodiscard]] bool SavingPreferences() const {return !m_QueuedSettings.empty() || m_WritingSettings.valid();}
        ~EditorSceneDialogs();
        void RememberTool(std::string name)
        {
            std::erase(m_RecentTools,name);
            m_RecentTools.insert(m_RecentTools.begin(),std::move(name));
            if(m_RecentTools.size()>12) m_RecentTools.resize(12);
            SaveProjectTools();
        }
        const char* ViewportName() const { return m_FullViewport ? "Viewport##Focused" : "Viewport"; }

        enum class Intent { None, New, Open, NewProject, OpenProject, Reopen, Recover, Close, PlayAfterSave };
        enum class Prompt { None, OpenPath, SavePath, Changes, OfferRecovery, Error };

        explicit EditorSceneDialogs(EditorContext& context) : m_Context(context) {}

        [[nodiscard]] Prompt GetPrompt() const noexcept { return m_Prompt; }
        [[nodiscard]] const std::string& GetError() const noexcept { return m_Error; }
        [[nodiscard]] bool IsBusy() const noexcept { return m_Prompt != Prompt::None; }
        void OfferRecovery()
        {
            if (!IsBusy() && m_Context.GetDocument().IsOpen() && m_Context.GetDocument().HasRecoverySnapshot())
            {
                m_Intent = Intent::Recover;
                m_Prompt = Prompt::OfferRecovery;
            }
        }
        [[nodiscard]] std::optional<bool> TakeCloseDecision() noexcept
        {
            return std::exchange(m_CloseDecision, std::nullopt);
        }

        [[nodiscard]] const EditorScenePlayStatus& GetScenePlayStatus() const noexcept
        {
            return m_PlayStatus;
        }

        [[nodiscard]] bool CanRequestScenePlay() const
        {
            using enum EditorScenePlayPhase;
            return !IsBusy() && !m_Context.PreparingViewportPlay() && m_Context.GetDocument().IsOpen() &&
                !m_Context.GetDocument().IsTransactionActive() &&
                m_PlayStatus.m_Phase != Queued && m_PlayStatus.m_Phase != Cooking &&
                m_PlayStatus.m_Phase != Running;
        }

        [[nodiscard]] bool RequestScenePlay(EditorScenePlayAction action)
        {
            if(auto pending=m_Context.Timeline().FlushWrites();!pending) {Report(pending);return false;}
            if (!CanRequestScenePlay())
            {
                return false;
            }
            if(action==EditorScenePlayAction::PackageCurrent || action==EditorScenePlayAction::PackageDefault)
            {
                const auto& doc=m_Context.GetDocument();
                if(m_Context.IsPlaying() || doc.IsDirty() || doc.HasDirtyBackgroundTab() ||
                    doc.HasPendingGameplayUpgrade() || m_Context.Timeline().Output()) return false;
                const auto& project=m_Context.GetProjectContext();
                const auto& start=project.GetDescriptor().m_StartupScene;
                auto scene=start.GetAssetPath();
                if(action==EditorScenePlayAction::PackageCurrent)
                {
                    if(doc.GetPath().empty()) return false;
                    auto entry=project.MakeAssetPath(doc.GetPath());
                    if(!entry.IsValid()) return false;
                    scene=entry.m_Path;
                }
                if(!scene.IsValid()) return false;
                const auto task=Ant::Guid::NewGuid();
                m_PlayRequest.emplace(EditorScenePlayRequest{project.GetProjectFile(),scene,task,true});
                m_PlayStatus={EditorScenePlayPhase::Queued,"Queued Windows build",task,true};
                m_PlayStatus.m_Entry=scene.ToString();
                return true;
            }
            m_PlayStatus = {};
            if (action == EditorScenePlayAction::SaveAndPlay)
            {
                m_Intent = Intent::PlayAfterSave;
                Save();
            }
            else
            {
                QueueScenePlay();
            }
            return true;
        }

        [[nodiscard]] std::optional<EditorScenePlayRequest> TakeScenePlayRequest() noexcept
        {
            return std::exchange(m_PlayRequest, std::nullopt);
        }

        void CancelScenePlay()
        {
            if (m_PlayStatus.m_Phase == EditorScenePlayPhase::Queued)
            {
                m_PlayRequest.reset();
                m_PlayStatus.m_Phase = EditorScenePlayPhase::Canceled;
                m_PlayStatus.m_Message = "Play canceled before cooking";
            }
            else if (m_PlayStatus.m_Phase == EditorScenePlayPhase::Cooking || m_PlayStatus.m_Phase == EditorScenePlayPhase::Running)
                m_PlayCancel = true;
        }

        [[nodiscard]] bool TakeScenePlayCancel() noexcept { return std::exchange(m_PlayCancel, false); }

        void SetScenePlayStatus(EditorScenePlayStatus status)
        {
            if(status.m_PackageOnly && (status.m_Phase==EditorScenePlayPhase::Completed ||
               status.m_Phase==EditorScenePlayPhase::Failed || status.m_Phase==EditorScenePlayPhase::Canceled))
            {
                m_LastPackage=status;
                if(status.m_Phase==EditorScenePlayPhase::Completed)
                    m_Notification="Windows package verified";
            }
            m_PlayStatus = std::move(status);
        }

        EditorScenePlayStatus m_LastPackage;
        void CopyActors(bool cut=false)
        {
            auto& doc=m_Context.GetDocument();
            if(const auto status=doc.CopySelection(cut);!status) Report(status);
            else m_Notification=std::string(cut?"Cut ":"Copied ")+std::to_string(doc.ClipboardCount())+
                               (doc.ClipboardCount()==1?" actor":" actors");
        }

        void Report(const Ant::Status& status)
        {
            if (!status)
            {
                Cancel();
                m_Error = status.GetError();
                m_Prompt = Prompt::Error;
            }
        }

        void Request(Intent intent)
        {
            if (IsBusy())
            {
                return;
            }
            m_Intent = intent;
            if (intent == Intent::Open)
            {
                m_Prompt = Prompt::OpenPath;
                return;
            }
            ConfirmOrContinue();
        }

        void NewLevel(EditorSceneDocument::LevelTemplate kind)
        {
            if(IsBusy()) return;
            m_LevelKind=kind;
            Request(Intent::New);
        }

        void SaveAll()
        {
            if(auto pending=m_Context.Timeline().FlushWrites();!pending) {Report(pending);return;}
            const auto status=m_Context.GetDocument().SaveNamedTabs();
            if(status) ++m_SaveCount;
            Report(status);
        }

        void Open(std::filesystem::path path)
        {
            if (IsBusy() && m_Prompt != Prompt::OpenPath)
            {
                return;
            }
            m_Intent = Intent::Open;
            m_OpenPath = std::move(path);
            ConfirmOrContinue();
        }

        void CreateProject(std::filesystem::path path, GameTemplate kind = GameTemplate::Blank,
            FirstWorkspace first=FirstWorkspace::Level)
        {
            m_Intent = Intent::NewProject;
            m_CreateKind = kind;
            m_FirstWorkspace = first;
            m_OpenPath = std::move(path);
            ConfirmOrContinue();
        }

        void OpenProject(std::filesystem::path path)
        {
            m_Intent = Intent::OpenProject;
            m_OpenPath = std::move(path);
            ConfirmOrContinue();
        }

        void Save(bool saveAs = false)
        {
            if (saveAs || m_Context.GetDocument().GetPath().empty())
            {
                m_Prompt = Prompt::SavePath;
                return;
            }
            AfterSave(m_Context.GetDocument().Save());
        }

        void SaveAs(const std::filesystem::path& path)
        {
            AfterSave(m_Context.GetDocument().SaveAs(path));
        }

        void Discard() { Continue(true); }

        void Cancel()
        {
            if (m_Intent == Intent::Close)
            {
                m_CloseDecision = false;
            }
            m_Intent = Intent::None;
            m_LevelKind=EditorSceneDocument::LevelTemplate::Empty;
            m_Prompt = Prompt::None;
            m_OpenPath.clear();
            m_Error.clear();
        }

    private:
        void ProcessSettings(bool wait);
        void CaptureSettings(bool wait);
        std::future<Ant::Result<std::string,std::string>> m_WritingSettings;
        std::string m_QueuedSettings;
        std::chrono::steady_clock::time_point m_WriteAfter{};
        void ConfirmOrContinue()
        {
            if (m_Context.GetDocument().IsDirty())
            {
                m_Prompt = Prompt::Changes;
                return;
            }
            Continue(false);
        }

        void AfterSave(const Ant::Status& status)
        {
            if (status)
            {
                ++m_SaveCount;
                Continue(false);
            }
            else
            {
                if (m_Intent == Intent::PlayAfterSave)
                {
                    m_PlayStatus = { EditorScenePlayPhase::Failed, status.GetError() };
                }
                Report(status);
            }
        }

        void Continue(bool discard)
        {
            const Intent intent = std::exchange(m_Intent, Intent::None);
            m_Prompt = Prompt::None;
            EditorSceneDocument& doc = m_Context.GetDocument();
            switch (intent)
            {
            case Intent::New: Report(doc.NewLevel(std::exchange(m_LevelKind,EditorSceneDocument::LevelTemplate::Empty),discard)); break;
            case Intent::Open: Report(doc.Open(m_OpenPath, discard)); break;
            case Intent::NewProject: Report(m_Context.CreateProject(m_OpenPath,discard,m_CreateKind,m_FirstWorkspace)); break;
            case Intent::OpenProject:
            {
                auto opened=m_Context.OpenProject(m_OpenPath,discard);
                Report(opened.IsValid() ? doc.OpenStartup() : Ant::Status::Failure(opened.GetErrorMessage()));
                if (!IsBusy()) OfferRecovery();
                break;
            }
            case Intent::Reopen: Report(doc.Reopen(discard)); break;
            case Intent::Recover: Report(doc.Recover(discard)); break;
            case Intent::Close:
                if (discard) doc.DiscardOwnRecovery();
                m_CloseDecision = true;
                break;
            case Intent::PlayAfterSave: QueueScenePlay(); break;
            case Intent::None: break;
            }
            m_OpenPath.clear();
        }

        void QueueScenePlay()
        {
            const auto& path = m_Context.GetDocument().GetPath();
            if (path.empty())
            {
                m_PlayStatus = { EditorScenePlayPhase::Failed, "Use Save and Play to choose a scene path." };
                return;
            }
            const auto& project = m_Context.GetProjectContext();
            const auto scene = project.MakeAssetPath(path);
            if (!scene.IsValid())
            {
                m_PlayStatus = { EditorScenePlayPhase::Failed, scene.GetErrorMessage() };
                return;
            }
            const auto task = Ant::Guid::NewGuid();
            m_PlayRequest.emplace(EditorScenePlayRequest{ project.GetProjectFile(), scene.m_Path, task });
            m_PlayStatus = { EditorScenePlayPhase::Queued, "Scene queued for cooking", task };
        }

        EditorContext& m_Context;
        Prompt m_Prompt = Prompt::None;
        EditorSceneDocument::LevelTemplate m_LevelKind=EditorSceneDocument::LevelTemplate::Empty;
        GameTemplate m_CreateKind = GameTemplate::Blank;
        FirstWorkspace m_FirstWorkspace=FirstWorkspace::Level;
        Intent m_Intent = Intent::None;
        std::filesystem::path m_OpenPath;
        std::string m_Error;
        std::optional<bool> m_CloseDecision;
        std::optional<EditorScenePlayRequest> m_PlayRequest;
        EditorScenePlayStatus m_PlayStatus;
        bool m_PlayCancel = false;
    };
}
