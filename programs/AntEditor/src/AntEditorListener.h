#pragma once

#include "AntEditorDemoScene.h"
#include "../../AntRuntime/src/RuntimeFramePacer.h"
#include "AntEditorRunMode.h"
#include "AntEditorScenePlayback.h"
#include "DebugUISystem.h"
#include "EditorContext.h"
#include "EditorCameraPilot.h"
#include "EditorAssetViewer.h"
#include "StaticMeshAsset.h"
#include "SceneRenderer.h"
#include "EditorPanelRegistry.h"
#include "EditorProjectBrowser.h"
#include "EditorProjectLoad.h"
#include "RuntimePackage.h"
#include "EditorSceneDocument.h"
#include "EngineLoop.h"
#include "FirstLightRenderer.h"
#include "ProjectShaderCompiler.h"
#include "Logging/Log.h"
#include "Misc/Assert.h"
#include "Misc/DiagnosticsReport.h"
#include "Serialization/Json.h"
#include "Templates/UniquePtr.h"

#if defined(_WIN32)
#include "../../Common/BgraPpmCapture.h"
#endif

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogAntEditor, Log, VeryVerbose);

namespace Ant::Editor
{
    namespace DiagnosticsReportBridge
    {
        inline std::mutex g_Mutex;
        inline EditorDiagnosticsModel* g_ActiveModel = nullptr;
        inline Ant::Core::Debug::DiagnosticsReportHandler g_PreviousHandler = nullptr;

        inline void HandleAntEditorDiagnosticsReport(const Ant::Core::DiagnosticsReport& report)
        {
            EditorDiagnosticsModel* model = nullptr;
            Ant::Core::Debug::DiagnosticsReportHandler previousHandler = nullptr;
            {
                std::scoped_lock lock(g_Mutex);
                model = g_ActiveModel;
                previousHandler = g_PreviousHandler;
            }

            if (model != nullptr)
            {
                model->AddReport(report);
            }
            if (previousHandler != nullptr)
            {
                previousHandler(report);
            }
        }
    }

    class AntEditorListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        explicit AntEditorListener(AntEditorRunMode runMode)
            : m_RunMode(runMode)
        {
        }

        Ant::Status OnInit(Ant::Application::EngineLoop& loop) override
        {
            InstallDiagnosticsReportHandler();
            m_Context.EnableStartupGeometryReads(m_RunMode.m_bEnableRenderer && m_RunMode.m_bEnableDebugUI);
            Ant::Core::Logger::Get().AddSink(
                m_Context.GetLogBufferSink(),
                Ant::Core::LogBacklogReplay::Replay);
            ANT_LOG(LogAntEditor, Display, "AntEditor context created");
            if (!m_RunMode.m_bRenderHidden && !m_RunMode.m_MaxFrames && !m_RunMode.m_PlaySmokeScene && !IsRenderSmoke())
                m_ProjectBrowser.LoadRecent(Ant::Game::GetExecutablePath().parent_path()/"Saved/RecentProjects.txt");

            if (auto* window = loop.GetMainWindow())
                m_ProjectBrowser.SetWindow(window->GetNativeHandle());
            if (m_RunMode.m_bShowProjectBrowser)
            {
                if(m_RunMode.m_BrowseProjects)
                    if(auto result=m_ProjectBrowser.BrowseProjects(PathFromUtf8(*m_RunMode.m_BrowseProjects));!result) return result;
                m_WelcomeContext=Ant::MakeUnique<EditorContext>();
                m_BrowserHandle = m_DebugUI.RegisterPanel(m_ProjectBrowser, 0);
                ANT_LOG(LogAntEditor, Display, "AntEditor project browser ready");
                return InitRenderer(loop);
            }

            if (m_RunMode.m_bEnableRenderer) m_Startup = StartupSample{};
            EditorProjectOpenResult projectOpenResult =
                m_Context.OpenProject(PathFromUtf8(m_RunMode.m_ProjectFile));
            if (!projectOpenResult.IsValid())
            {
                ANT_LOG(
                    LogAntEditor,
                    Error,
                    "Failed to open project {}: {}",
                    m_RunMode.m_ProjectFile,
                    projectOpenResult.GetErrorMessage());
                return Ant::Status::Failure("Failed to open project: " +
                    projectOpenResult.GetErrorMessage());
            }
            ANT_LOG(
                LogAntEditor,
                Display,
                "Project opened: {}",
                m_Context.GetProjectContext().GetProjectName());
            ANT_LOG(
                LogAntEditor,
                Display,
                "Asset Browser registry entries: {} diagnostics={}",
                m_Context.GetAssetBrowserModel().GetEntries().size(),
                m_Context.GetAssetBrowserModel().GetDiagnosticsCount());
            if (IsRenderSmoke())
            {
                std::vector<Ant::Asset::AssetHandle> acquisitions;
                const auto demo = BuildAntEditorDemoScene(m_Context.GetWorld(), m_Context.GetAssetManager(), acquisitions);
                if (!demo) return demo;
                m_Context.AdoptWorldAssetAcquisitions(std::move(acquisitions));
                m_Context.GetAssetBrowserModel().Refresh();
            }
            else
            {
                const auto startup = m_Context.GetDocument().OpenStartup();
                if (!startup)
                {
                    ANT_LOG(LogAntEditor, Error, "Failed to open startup scene: {}", startup.GetError());
                    return startup;
                }
                if(m_RunMode.m_Timeline || m_RunMode.m_SequenceFrame || m_RunMode.m_PlaySequence)
                {
                    auto& timeline=m_Context.Timeline();
                    if(auto status=timeline.Open(m_Context);!status) return status;
                    if(m_RunMode.m_SequenceExport)
                    {
                        const auto [first,last]=*m_RunMode.m_SequenceExport;
                        if(auto status=timeline.BeginExport(m_Context,first,last,m_RunMode.m_ExportMovie.value_or(false),
                            m_RunMode.m_SequenceSize.value_or(SequenceOutputSize{}));!status) return status;
                    }
                    if(m_RunMode.m_SequenceFrame || m_RunMode.m_PlaySequence)
                    {
                        if(!timeline.Data().HasKeys()) return Ant::Status::Failure("The level has no playable sequence");
                        if(m_RunMode.m_SequenceFrame && *m_RunMode.m_SequenceFrame>timeline.Data().m_LastFrame)
                            return Ant::Status::Failure("Requested frame exceeds the end of the sequence");
                        if(m_RunMode.m_SequenceFrame) timeline.Seek(*m_RunMode.m_SequenceFrame);
                        if(m_RunMode.m_PlaySequence) {timeline.m_Loop=false;timeline.TogglePlay();}
                    }
                }
                const auto& graph=m_RunMode.m_Workspace.m_References;
                if(!graph.empty())
                {
                    auto asset=Ant::Asset::AssetReference::Parse(graph);
                    if(!asset || !m_Context.GetAssetRegistry().FindByPath(asset.GetValue().GetAssetPath()))
                        return Ant::Status::Failure("Asset not found in this project: "+graph);
                }
                if(!m_RunMode.m_Workspace.m_PaintAsset.empty())
                {
                    const auto parsed=Ant::Asset::AssetReference::Parse(m_RunMode.m_Workspace.m_PaintAsset);
                    const auto* entry=parsed?m_Context.GetAssetRegistry().FindByPath(parsed.GetValue().GetAssetPath()):nullptr;
                    if(!entry || entry->m_Type!=Ant::Asset::AssetType::Material)
                        return Ant::Status::Failure("Choose a material in this project");
                    m_RunMode.m_Workspace.m_PaintAsset=Ant::Asset::AssetReference::FromIdAndPath(
                        entry->m_Id,entry->m_Path,entry->m_Type).ToSerializedString();
                }
                for(const auto& tab:m_RunMode.m_AssetTabs)
                    if(auto status=m_Context.AssetViewer().RememberTab(tab); !status) return status;
                if (m_RunMode.m_InspectAsset)
                {
                    const auto preview=m_Context.AssetViewer().Open(*m_RunMode.m_InspectAsset);
                    if(!preview) return preview;
                    if(m_RunMode.m_NativeTexture)
                    {
                        if(!m_Context.AssetViewer().Texture()) return Ant::Status::Failure("--texture-native requires a texture");
                        m_Context.AssetViewer().m_NativeTexture=true;
                    }
                    if(m_RunMode.m_MaterialLevel)
                        if(auto state=m_Context.AssetViewer().SetLevelPreview(true);!state) return state;
                    if(m_RunMode.m_MaterialGraph)
                    {
                        if(!m_Context.AssetViewer().GraphEditable())
                            return Ant::Status::Failure("Open an editable base material to inspect its graph");
                        m_Context.AssetViewer().m_ShowGraph=true;
                    }
                }
                if (!m_RunMode.m_SelectActors.empty())
                {
                    const auto selected=m_Context.SelectActors(m_RunMode.m_SelectActors);
                    if (!selected)
                    {
                        ANT_LOG(LogAntEditor, Error, "Selection failed: {}", selected.GetError());
                        return selected;
                    }
                    if(m_RunMode.m_Workspace.m_PilotFormat)
                        if(auto pilot=EditorCameraPilot::FromSelection(m_Context);!pilot)
                            return Ant::Status::Failure(pilot.GetError());
                    if(m_RunMode.m_Isolate)
                        if(auto state=m_Context.ToggleIsolation();!state) return state;
                }
                if(m_RunMode.m_StudioShape)
                    if(auto state=m_Context.AssetViewer().SetShape(*m_RunMode.m_StudioShape);!state) return state;
                if(m_RunMode.m_StudioPreset)
                    if(auto state=m_Context.AssetViewer().SetLightPreset(*m_RunMode.m_StudioPreset);!state) return state;
                const auto& path = m_Context.GetDocument().GetPath();
                ANT_LOG(LogAntEditor, Display, "Scene document opened: {} actors={}",
                    path.empty() ? "Untitled" : path.filename().string(), m_Context.GetWorld().GetActorCount());
            }

            if (m_RunMode.m_PlaySmokeScene)
            {
                const auto open = m_Context.GetDocument().Open(*m_RunMode.m_PlaySmokeScene);
                if (!open)
                {
                    return open;
                }
            }

            if(m_RunMode.m_ProfileFile)
                m_Context.m_Performance.Begin(m_RunMode.m_MaxFrames,true);
            m_Context.m_Performance.m_Open=m_RunMode.m_bPerformance;
            m_Context.m_Performance.m_Page=m_RunMode.m_PerformancePage;
            m_Context.m_Performance.m_FrameLimit=m_RunMode.m_EditorHz;
            if (m_RunMode.m_bEnableDebugUI || m_RunMode.m_PlaySmokeScene)
            {
                m_PanelRegistry = Ant::MakeUnique<EditorPanelRegistry>(m_Context,m_RunMode.m_Workspace);
            }
            if (m_RunMode.m_bEnableDebugUI)
            {
                m_PanelRegistry->Register(m_DebugUI);
                if(m_RunMode.m_SoloLight && !m_PanelRegistry->SoloSelectedLight())
                    return Ant::Status::Failure("Select an enabled light in the active level");
                ANT_LOG(LogAntEditor, Display, "AntEditor panels registered");
                if (m_RunMode.m_PlayInViewport)
                    if (auto launch = m_Context.RequestViewportPlay(); !launch) return launch;
            }
            if (m_RunMode.m_PlaySmokeScene)
            {
                if (!m_PanelRegistry->RequestScenePlay(m_RunMode.m_bPackageLevel?
                    EditorScenePlayAction::PackageCurrent:EditorScenePlayAction::PlaySaved))
                {
                    return Ant::Status::Failure("Could not request playback of the active scene");
                }
                m_PlaySmokeDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(m_RunMode.m_bPackageLevel?240:25);
            }

            if (m_RunMode.m_bEnableRenderer)
            {
                return InitRenderer(loop);
            }

            return Ant::Status::Success();
        }

        Ant::Status TickLauncher(Ant::Application::EngineLoop& loop)
        {
            if(!m_Opening.Active())
            {
                auto request=m_ProjectBrowser.TakeRequest();
                if(m_RunMode.m_StartupSmokeProject && m_BrowserFrames>0)
                    request=EditorProjectBrowser::Request{PathFromUtf8(*m_RunMode.m_StartupSmokeProject)};
                if(request)
                {
                    const auto requested=StartupClock::now();
                    const auto started=m_Opening.Begin(m_Context,std::move(*request));
                    if(!started)
                    {
                        if(m_RunMode.m_StartupSmokeProject) return started;
                        m_ProjectBrowser.ReportError(started.GetError());
                    }
                    else
                    {
                        m_Startup=StartupSample{.request=requested,.browser=true};
                        m_ProjectBrowser.ShowOpening(&m_Opening);
                        m_LoadFrames=0;
                        m_ReadyShown=false;
                    }
                }
            }

            if(m_Opening.Active())
            {
                const bool ready=m_Opening.Ready();
                // The original bounded activation check reserves all but one
                // frame for the opened level. Interactive sessions never wait
                // for the project on a frame that is still displaying progress.
                const bool bounded=m_RunMode.m_StartupSmokeProject &&
                    (!m_RunMode.m_LoadingCapture || m_BrowserFrames+2>=m_RunMode.m_MaxFrames);
                if(bounded || (ready && (m_ReadyShown || m_PendingClose.IsValid())))
                {
                    const auto status=m_Opening.Finish();
                    m_ProjectBrowser.ShowOpening(nullptr);
                    const auto info=m_Opening.Progress();
                    ANT_LOG(LogAntEditor,Display,"Project load seconds={} loadingFrames={} indexed={} imported={} cancelled={}",
                        info.seconds,m_LoadFrames,info.scanned,info.loaded,m_Opening.Cancelled());
                    if(m_PendingClose.IsValid())
                    {
                        const auto result=loop.ResolveDeferredClose(std::exchange(m_PendingClose,{}),
                            Ant::Application::CloseResolution::Allow);
                        return result==Ant::Application::CloseResolutionStatus::AppliedAllow?
                            Ant::Status::Success():Ant::Status::Failure("Could not close the project browser");
                    }
                    if(!status)
                    {
                        if(m_RunMode.m_StartupSmokeProject) return status;
                        m_ProjectBrowser.ReportError(m_Opening.Cancelled()?std::string{}:status.GetError());
                    }
                    else
                    {
                        if(auto shutdown=m_Renderer->Shutdown();!shutdown) return shutdown;
                        m_Renderer.reset();
                        m_RenderSmokeTracker={};
                        (void)m_DebugUI.UnregisterPanel(m_BrowserHandle);
                        m_WelcomeContext.Reset();
                        m_RunMode.m_bShowProjectBrowser=false;
                        m_PanelRegistry=Ant::MakeUnique<EditorPanelRegistry>(m_Context,m_RunMode.m_Workspace);
                        m_PanelRegistry->Register(m_DebugUI);
                        ANT_LOG(LogAntEditor,Display,"Project opened: {}",m_Context.GetProjectContext().GetProjectName());
                        ANT_LOG(LogAntEditor,Display,"AntEditor panels registered");
                        return InitRenderer(loop);
                    }
                }
                else
                {
                    m_ReadyShown=ready;
                    ++m_LoadFrames;
                }
            }

            // The browser panel belongs to the UI thread. Until Finish, its
            // renderer reads an empty world and never accesses the target
            // asset manager, project, world or play session.
            ++m_BrowserFrames;
            m_ProjectBrowser.PrepareInterface(m_WelcomeContext->m_Appearance);
            auto status=m_RenderSmokeTracker.Tick(*m_Renderer,nullptr);
            if(status && m_RunMode.m_bRenderHidden) return m_ProjectBrowser.CheckInterfaceFrame();
            return status;
        }

        Ant::Status Tick(Ant::Application::EngineLoop& loop, double seconds) override
        {
            if(m_RunMode.m_bShowProjectBrowser)
            {
                const auto startup=TickLauncher(loop);
                if(!startup || m_RunMode.m_bShowProjectBrowser) return startup;
            }

            m_Context.PollManagedComponentSchema();
            if (m_Renderer && !m_RunMode.m_bShowProjectBrowser &&
                m_RenderProject != m_Context.GetProjectContext().GetProjectFile())
            {
                if (auto shutdown = m_Renderer->Shutdown(); !shutdown) return shutdown;
                m_Renderer.reset();
                m_RenderSmokeTracker = {};
                if (auto init = InitRenderer(loop); !init) return init;
            }
            auto& viewer=m_Context.AssetViewer();
            if(!m_RunMode.m_AssetCycle.empty() && m_Renderer)
            {
                if(auto checked=AdvanceAssetCheck(m_Renderer->GetCompletedFrameCount());!checked) return checked;
            }
            if (const auto update=viewer.Advance(seconds); !update)
            {
                if(!m_RunMode.m_AssetCycle.empty()) return update;
                viewer.m_Error=update.GetError();
                viewer.m_Animate=false;
                ANT_LOG(LogAntEditor, Warning, "Asset preview: {}", viewer.m_Error);
            }
            if (m_RunMode.m_CheckPlayCycles)
                if (auto check=AdvancePlayCheck(m_Renderer->GetCompletedFrameCount()); !check) return check;
            const bool preparingPlay = m_Context.PreparingViewportPlay();
            if (const auto play = m_Context.TickPlay(seconds); !play)
            {
                if (m_RunMode.m_bRenderHidden && (m_RunMode.m_PlayInViewport || m_RunMode.m_CheckPlayCycles)) return play;
                if (preparingPlay) m_Context.m_CaptureError = play.GetError();
                if (m_PanelRegistry) m_PanelRegistry->SetScenePlayStatus({EditorScenePlayPhase::Failed, play.GetError()});
                ANT_LOG(LogAntEditor, Warning, "Viewport Play stopped: {}", play.GetError());
            }
            else if (preparingPlay && m_Context.IsPlaying())
            {
                const auto state = m_Context.GetPlayManagedState();
                ANT_LOG(LogAntEditor, Display, "Viewport Play ready managed={} cached={} preparationMs={:.3f}",
                    state ? state->m_ComponentCount : 0, state && state->m_bCacheHit, m_Context.ManagedSchemaBuildMs());
            }
            if (m_Renderer != nullptr)
            {
                const auto now = std::chrono::steady_clock::now();
                if (now >= m_NextShaderRefresh)
                {
                    m_NextShaderRefresh = now + std::chrono::seconds(1);
                    const auto status = m_Renderer->ReloadProjectShaders();
                    const auto message = status ? std::string{} : status.GetError();
                    if (!message.empty() && message != m_LastShaderLoadError)
                        ANT_LOG(LogAntEditor, Warning, "Project shader rebuild failed: {}", message);
                    m_LastShaderLoadError = message;
                }
                const bool bSelectionCleared =
                    m_Context.GetSelection().ClearInvalidSelection(m_Context.GetWorld());
                (void)bSelectionCleared;
                if (m_RunMode.m_CheckPlayCycles)
                    if (auto check=CheckPlayRestore(m_Renderer->GetCompletedFrameCount()); !check) return check;
                const bool studioView=viewer.Active() && !viewer.InLevel();
                m_Renderer->SetEditorScene(m_Context.GetViewportWorld(),m_Context.GetViewportAssetResolver(),
                    studioView,m_RunMode.m_RetainLevel,m_Context.IsPlaying());
                auto& preview = m_Context.GetLightingPreview();
                if(auto comparison=UpdateComparison();!comparison) return comparison;
                const bool compare=std::exchange(preview.m_Compare,false);
            m_Renderer->SetLightPreview(m_PanelRegistry && !compare
                ? m_PanelRegistry->LightPreview() : Ant::SharedPtr<const Ant::Render::SceneLightPreview>{});
                if(preview.m_Changed || studioView!=m_StudioLighting || compare!=m_ComparingLight || m_PlayLighting!=m_Context.IsPlaying())
                {
                    // An asset has its own preview rig. Level overrides must not replace that rig.
                    m_ComparingLight=compare;
                    m_StudioLighting=studioView;
                    m_PlayLighting=m_Context.IsPlaying();
                    if(m_StudioLighting)
                    {
                        auto studio=preview.m_StartupLighting;
                        studio.m_Daylight.reset();
                        studio.m_ExposureEV=0;
                        m_Renderer->SetSceneLighting(studio);
                    }
                    else m_Renderer->SetSceneLighting(compare?preview.m_StartupLighting:preview.m_Lighting);
                    preview.m_Changed=false;
                }
                auto requested=std::exchange(m_Context.m_CaptureRequest,ViewportCapture::None);
                if(m_Context.m_PreviewAfterSave && !m_RunMode.m_bRenderHidden && m_Renderer->GetCompletedFrameCount()>=32)
                {
                    const auto& doc=m_Context.GetDocument();
                    if(*m_Context.m_PreviewAfterSave!=doc.GetSceneId() || doc.IsDirty())
                        m_Context.m_PreviewAfterSave.reset();
                    else if(requested==ViewportCapture::None && !viewer.Active() && !m_Context.IsPlaying() &&
                        !m_Context.Timeline().Viewing() && !doc.IsTransactionActive() &&
                        m_Context.GetLightingView()==Ant::Render::LightingDebugView::Lit &&
                        m_Context.GetTransformPreview().empty() && m_Renderer->GetLastEditorViewportCaptureSource().m_Texture)
                    {
                        m_Context.m_PreviewAfterSave.reset();
                        requested=ViewportCapture::ProjectPreview;
                    }
                }
                const bool lastCapture=(m_RunMode.m_bCaptureCover || m_RunMode.m_bCapturePreview || m_RunMode.m_bScreenshot) &&
                    m_Renderer->GetCompletedFrameCount()+1==m_RunMode.m_MaxFrames;
                auto& timeline=m_Context.Timeline();
                timeline.Synchronize(m_Context);
                m_Renderer->SuppressEditorGrid(lastCapture || requested!=ViewportCapture::None || m_Context.IsPlaying() ||
                    viewer.Active() || timeline.Viewing());
                if(!timeline.Viewing()) m_Renderer->ClearSequenceFrame();
                if(viewer.Active())
                {
                    m_Renderer->SetEditorView(&viewer.Camera());
                    if(viewer.InLevel()) m_Renderer->SetEditorHiddenActors(m_Context.HiddenActors());
                    else m_Renderer->SetEditorHiddenActors({});
                    m_Renderer->SetTransformPreview({});
                    m_Renderer->SetScenePreview(Ant::Render::LightingDebugView::Lit,{});
                }
                else if(timeline.Viewing())
                {
                    m_Renderer->SetEditorView(m_Context.GetEditorView());
                    m_Renderer->SetEditorHiddenActors(m_Context.HiddenActors());
                    const bool strict=m_RunMode.m_bRenderHidden && (m_RunMode.m_SequenceFrame || m_RunMode.m_PlaySequence);
                    if(auto applied=m_Renderer->SetSequenceFrame(timeline.Data(),timeline.Frame(),strict);!applied) return applied;
                    m_Renderer->SetScenePreview(m_Context.GetLightingView(),{});
                    timeline.Advance(seconds);
                }
                else
                {
                    m_Renderer->SetEditorView(m_Context.GetEditorView());
                    m_Renderer->SetEditorHiddenActors(m_Context.HiddenActors());
                    m_Renderer->SetTransformPreview(m_Context.GetTransformPreview());
                    m_Renderer->SetScenePreview(m_Context.GetLightingView(), m_Context.IsPlaying()
                        ? Ant::Scene::ActorHandle{} : m_Context.GetSelection().GetSelectedActor(),
                        m_Context.GetSelection().GetAdditionalActors(),m_Context.ShouldOutlineSelection() && !lastCapture && requested==ViewportCapture::None);
                }
                if (m_RunMode.m_bSmokeResize && m_ResizeSmokeFrame == 0)
                {
                    m_Renderer->Resize(960, 540);
                }
                else if (m_RunMode.m_bSmokeResize &&
                    (m_ResizeSmokeFrame == 1 || m_ResizeSmokeFrame == 2))
                {
                    m_Renderer->Resize(0, 0);
                }
                else if (m_RunMode.m_bSmokeResize && m_ResizeSmokeFrame == 3)
                {
                    m_Renderer->Resize(1280, 720);
                }
                const bool exporting=timeline.Output()!=nullptr;
                // During a bounded hidden capture the first frame discovers virtual
                // assets. Publish each outstanding batch before the next frame.
                const bool fixedPreview=m_RunMode.m_bRenderHidden &&
                    (m_RunMode.m_WaitForPreviews || m_RunMode.m_SequenceExport);
                if (!fixedPreview && m_RunMode.m_PacePreviewPublication)
                    m_Context.BeginVirtualPreviewFrame(m_Renderer->AreVirtualPreviewPipelinesReady());
                if(fixedPreview)
                {
                    const auto stats=m_Context.GetVirtualPreviewStats();
                    if(stats.m_Pending || stats.m_Failed)
                    {
                        if(!m_PreviewDeadline) m_PreviewDeadline=std::chrono::steady_clock::now()+std::chrono::minutes(3);
                        if(auto ready=m_Context.WaitForVirtualPreviews(*m_PreviewDeadline);!ready) return ready;
                    }
                }
                auto& performance=m_Context.m_Performance;
                const bool measure=performance.Collecting();
                const char* label=viewer.InLevel()?"MaterialLevel":viewer.Active()?(viewer.Material()?"Material":viewer.Texture()?"Texture":"Mesh"):
                    m_Context.IsSimulating()?"Simulation":m_Context.IsPlaying()?"Play":
                    m_Context.PreparingViewportPlay()?"PreparingPlay":timeline.Viewing()?"Sequence":"Level";
                const auto hz=performance.m_FrameLimit;
                if(hz!=m_ActiveLimit)
                {
                    m_Pacer.reset();
                    if(hz) m_Pacer.emplace(hz);
                    m_ActiveLimit=hz;
                    performance.ResetInterval();
                }
                m_PacingMs=-1;
                // In a bounded diagnostic run compare adjacent 60-frame
                // blocks against the same streaming and visibility state.
                const bool reuseDepth=m_RunMode.m_CompareEditorDepth?
                    ((m_Renderer->GetCompletedFrameCount()/60)%2)!=0:m_RunMode.m_ReuseEditorDepth;
                m_Renderer->ReuseStationaryEditorDepth(reuseDepth && !viewer.Active() &&
                    !timeline.Viewing() && !m_Context.IsPlaying() && m_Context.GetTransformPreview().empty() &&
                    m_Context.GetLightingView()==Ant::Render::LightingDebugView::Lit);
                m_Renderer->SetVSync(hz==0);
                m_Renderer->CaptureFrameTiming(measure);
                if(m_RunMode.m_bEnableDebugUI)
                    m_ProjectBrowser.PrepareInterface(m_Context.m_Appearance);
                const auto drawStart=m_Startup?StartupClock::now():StartupClock::time_point{};
                Ant::Render::RenderFrameResult frame;
                const Ant::Status frameStatus = m_RenderSmokeTracker.Tick(*m_Renderer,measure?&frame:nullptr);
                if (!frameStatus)
                {
                    return frameStatus;
                }
                if(m_RunMode.m_bRenderHidden && m_RunMode.m_bEnableDebugUI)
                if(auto ui=m_ProjectBrowser.CheckInterfaceFrame();!ui) return ui;
                if (m_Startup && m_Renderer->GetCompletedFrameCount())
                    ReportStartup(drawStart);
                // No present when minimized. Still pace the suspended tick.
                if(m_Pacer && m_PacingMs<0) (void)m_Pacer->Align();
                if(measure)
                {
                    performance.Record(frame,label,std::max(0.,m_PacingMs),hz);
                    if(frame.m_bPresented)
                    {
                        const auto previewStats=m_Context.GetVirtualPreviewStats();
                        performance.Annotate(m_Renderer->GetLastSceneRenderStats(),previewStats.m_Ready,
                            previewStats.m_Pending,previewStats.m_Failed,m_Renderer->GetLastSceneSyncStats(),
                            previewStats.m_CacheHits,previewStats.m_Staged);
                        performance.AnnotateManagedTypes(m_Context.IsManagedSchemaPending(),
                            m_Context.ManagedSchemaBuildMs(),m_Context.GetManagedSchemaBuildCacheHit());
                    }
                }
                else
                {
                    performance.ResetInterval();
                    // A pinned frame may still have timestamps pending. Poll the
                    // completed fence, without a device flush or additional draws.
                    if(performance.m_Open && performance.m_Frozen && !performance.Samples().empty() &&
                       performance.Samples().back().gpu<0)
                        performance.Match(m_Renderer->PollGpuTimings());
                }
                if(std::exchange(performance.m_Save,false))
                {
                    const auto path=m_Context.GetProjectContext().GetProjectRoot()/"Saved/Editor/Profiles"/
                        ("Frames-"+Ant::Guid::NewGuid().ToString()+".csv");
                    if(auto status=performance.WriteCsv(path);!status) m_Context.m_CaptureError=status.GetError();
                    else m_Context.m_CaptureNotice="Frame profile saved in Saved/Editor/Profiles";
                }
                const auto preparation=m_Context.GetVirtualPreviewStats();
                if(fixedPreview && (preparation.m_Failed ||
                    (preparation.m_Pending && (m_Renderer->GetCompletedFrameCount()>=m_RunMode.m_MaxFrames ||
                        (timeline.Output() && !timeline.Output()->m_Warmup)))))
                    return Ant::Status::Failure("Virtual previews are incomplete at the capture frame");
                if(exporting && preparation.m_Failed)
                {
                    timeline.CancelExport();
                    m_Context.m_CaptureError="Cannot export while virtual asset previews have errors";
                }
                if(exporting && timeline.NeedsCapture(!fixedPreview && preparation.m_Pending!=0))
                {
                    if(auto saved=CaptureSequenceFrame();!saved)
                    {
                        timeline.CancelExport();
                        if(m_RunMode.m_SequenceExport) return saved;
                        m_Context.m_CaptureError=saved.GetError();
                    }
                }
                if(requested!=ViewportCapture::None)
                {
                    if(auto saved=CapturePng(requested);!saved)
                    {
                        if(requested==ViewportCapture::ProjectPreview)
                            ANT_LOG(LogAntEditor,Warning,"Project preview unavailable: {}",saved.GetError());
                        else m_Context.m_CaptureError=saved.GetError();
                    }
                }
                if(lastCapture)
                {
                    if(m_RunMode.m_bCaptureCover)
                        if(auto saved=CapturePng(ViewportCapture::ProjectCover);!saved) return saved;
                    if(m_RunMode.m_bCapturePreview)
                        if(auto saved=CapturePng(ViewportCapture::ProjectPreview);!saved) return saved;
                    if(m_RunMode.m_bScreenshot)
                        if(auto saved=CapturePng(ViewportCapture::Screenshot);!saved) return saved;
                }
                if (m_RunMode.m_bSmokeResize)
                {
                    ++m_ResizeSmokeFrame;
                    if (m_ResizeSmokeFrame == 6)
                    {
                        const Ant::Status resizeStatus = ValidateResizeSmoke();
                        if (!resizeStatus)
                        {
                            m_RenderSmokeTracker.Fail(resizeStatus);
                        }
                        return resizeStatus;
                    }
                }
            }

            if (m_PendingClose.IsValid() && m_PanelRegistry)
            {
                if (auto decision = m_PanelRegistry->TakeCloseDecision())
                {
                    auto& scenes=m_Context.GetDocument();
                    if (*decision && scenes.HasDirtyBackgroundTab())
                    {
                        // The prompt approved only the front document. Visit every other dirty
                        // document before letting the platform close the window.
                        const auto closed=scenes.CloseTab(scenes.GetSceneId(),true);
                        if (closed && !scenes.IsDirty())
                            for (const auto& tab:scenes.Tabs())
                                if (tab.m_bDirty && !tab.m_bActive)
                                {
                                    (void)scenes.SwitchTab(tab.m_Scene);
                                    break;
                                }
                        if (closed && scenes.IsDirty() && m_PanelRegistry->BeginClosePrompt())
                            return Ant::Status::Success();
                        *decision=false;
                    }
                    const auto resolved = loop.ResolveDeferredClose(std::exchange(m_PendingClose, {}),
                        *decision ? Ant::Application::CloseResolution::Allow : Ant::Application::CloseResolution::Cancel);
                    if (resolved == Ant::Application::CloseResolutionStatus::AppliedAllow)
                        return Ant::Status::Success();
                    if (resolved != Ant::Application::CloseResolutionStatus::AppliedCancel)
                        return Ant::Status::Failure("Could not resolve the pending editor close request");
                }
            }
            TickScenePlayback(loop);
            UpdateRecoverySnapshot();
            return Ant::Status::Success();
        }

        Ant::Application::CloseDecision OnCloseRequested(Ant::Application::EngineLoop&,
            Ant::Application::IWindow&, Ant::Application::CloseRequestId request, Ant::Application::CloseReason reason) override
        {
            using Ant::Application::CloseDecision;
            if(m_RunMode.m_bShowProjectBrowser)
            {
                if(m_Opening.Active() && reason!=Ant::Application::CloseReason::FatalShutdown &&
                    reason!=Ant::Application::CloseReason::MaxFrames)
                {
                    (void)m_Opening.Cancel();
                    m_PendingClose=request;
                    return CloseDecision::Defer;
                }
                return CloseDecision::Allow;
            }
            if(auto pending=m_Context.Timeline().FlushWrites();!pending)
            {
                if(reason!=Ant::Application::CloseReason::FatalShutdown && reason!=Ant::Application::CloseReason::MaxFrames)
                {
                    m_Context.m_CaptureError="The timeline has unsaved keys. Return to the sequence to retry, save a copy or discard. "+pending.GetError();
                    return CloseDecision::Cancel;
                }
                ANT_LOG(LogAntEditor,Error,"Sequence save failed on shutdown: {}",pending.GetError());
                if(auto saved=m_Context.Timeline().PreserveDraft();!saved)
                    ANT_LOG(LogAntEditor,Error,"Sequence recovery failed: {}",saved.GetError());
                m_RenderSmokeTracker.Fail(pending);
            }
            if (reason == Ant::Application::CloseReason::MaxFrames && m_RunMode.m_ViewportCapture && !m_bViewportCaptureAttempted)
            {
                m_bViewportCaptureAttempted = true;
                const auto capture = CaptureEditorViewport();
                if (!capture)
                {
                    ANT_LOG(LogAntEditor, Error, "Editor viewport capture failed: {}", capture.GetError());
                    m_RenderSmokeTracker.Fail(capture);
                }
            }
            if (reason == Ant::Application::CloseReason::MaxFrames && m_RunMode.m_PlayInViewport &&
                m_RunMode.m_bRenderHidden && !m_Context.IsPlaying())
                m_RenderSmokeTracker.Fail(Ant::Status::Failure("Play was not ready at the capture frame"));
            m_Context.StopPlay();
            if(reason!=Ant::Application::CloseReason::FatalShutdown && m_Context.AssetViewer().IsDirty())
            {
                if (!m_Renderer || !m_PanelRegistry || !m_PanelRegistry->BeginClosePrompt()) return CloseDecision::Cancel;
                m_PendingClose=request;
                return CloseDecision::Defer;
            }
            auto& scenes=m_Context.GetDocument();
            if (!scenes.IsDirty() && scenes.HasDirtyBackgroundTab())
            {
                for (const auto& tab:scenes.Tabs())
                    if (tab.m_bDirty && !tab.m_bActive)
                    {
                        if (!scenes.SwitchTab(tab.m_Scene)) return CloseDecision::Cancel;
                        break;
                    }
            }
            if (!scenes.IsDirty()) return CloseDecision::Allow;
            if (reason == Ant::Application::CloseReason::FatalShutdown)
            {
                const auto recovery = m_Context.GetDocument().WriteRecovery();
                if (!recovery) ANT_LOG(LogAntEditor, Error, "Recovery snapshot failed: {}", recovery.GetError());
                return CloseDecision::Allow;
            }
            if (!m_Renderer || !m_PanelRegistry || !m_PanelRegistry->BeginClosePrompt()) return CloseDecision::Cancel;
            m_PendingClose = request;
            return CloseDecision::Defer;
        }

        bool OnInput(Ant::Application::EngineLoop&, Ant::Application::IWindow&,
                     const Ant::Application::InputEvent& event) override
        {
            if(m_RunMode.m_bShowProjectBrowser) return false;
            if (m_Renderer && !m_Context.IsInspectingAsset() && !m_Context.GetLightingPreview().m_Presets.empty() &&
                event.m_Type == Ant::Application::InputEventType::KeyDown && event.m_Key.m_KeyCode == 0x75 &&
                !event.m_Key.m_bIsRepeat)
            {
                auto& preview = m_Context.GetLightingPreview();
                const auto next = std::upper_bound(preview.m_Presets.begin(),preview.m_Presets.end(),preview.m_Preset);
                return preview.SelectPreset(next==preview.m_Presets.end() ? preview.m_Presets.front() : *next);
            }
            // The editor toolbar owns Stop and single-step. Do not also pause the game clock.
            if (m_Context.IsPlaying() && (event.m_Type==Ant::Application::InputEventType::KeyDown ||
                event.m_Type==Ant::Application::InputEventType::KeyUp) &&
                (event.m_Key.m_KeyCode==0x1b || event.m_Key.m_KeyCode==0x79)) return false;
            return m_Context.HandlePlayInput(event);
        }

        void OnExit(Ant::Application::EngineLoop&) override
        {
            if(m_Opening.Active())
            {
                (void)m_Opening.Cancel();
                (void)m_Opening.Finish();
                m_ProjectBrowser.ShowOpening(nullptr);
            }
            if(m_RunMode.m_LoadingCapture && !m_LoadCaptured)
                m_RenderSmokeTracker.Fail(Ant::Status::Failure("Could not capture the project opening screen"));
            const bool bRendererWasInitialized = m_bRendererInitialized;
            const bool bTonemapSupported = m_Renderer && m_Renderer->SupportsHdrPostProcess();
            if(m_RunMode.m_SequenceExport && !m_SequenceComplete && m_RenderSmokeTracker.GetStatus())
                m_RenderSmokeTracker.Fail(Ant::Status::Failure("Sequence export did not complete"));
            if (m_RunMode.m_ViewportCapture && !m_bViewportCaptureAttempted && m_RenderSmokeTracker.GetStatus())
            {
                auto missing = Ant::Status::Failure("Editor exited before the --max-frames viewport capture point");
                ANT_LOG(LogAntEditor, Error, "{}", missing.GetError());
                m_RenderSmokeTracker.Fail(std::move(missing));
            }
            if (m_Renderer != nullptr)
            {
                if (m_RunMode.m_bCaptureFrameReport && !m_bViewportFrameReportEmitted && !m_Renderer->GetLastFrameReport().empty())
                    ANT_LOG(LogAntEditor, Display, "AntRenderFrameReport {}", m_Renderer->GetLastFrameReport());
                if(m_RunMode.m_ProfileFile && m_RenderSmokeTracker.GetStatus())
                {
                    auto& data=m_Context.m_Performance;
                    data.Match(m_Renderer->FlushGpuTimings());
                    if(data.Samples().size()!=m_RunMode.m_MaxFrames)
                        m_RenderSmokeTracker.Fail(Ant::Status::Failure("Profile is missing rendered frames"));
                    else if(auto saved=data.WriteCsv(PathFromUtf8(*m_RunMode.m_ProfileFile));!saved)
                        m_RenderSmokeTracker.Fail(saved);
                    else
                    {
                        const auto gpu=data.Stats(&EditorPerformance::Sample::gpu);
                        const auto present=data.Stats(&EditorPerformance::Sample::interval);
                        ANT_LOG(LogAntEditor,Display,"Editor timings frames={} gpuSamples={} intervalP95ms={} gpuP95ms={}",
                            data.Samples().size(),gpu.count,present.p95,gpu.p95);
                    }
                }
                const Ant::Status shutdownStatus = m_Renderer->Shutdown();
                if (!shutdownStatus)
                {
                    m_RenderSmokeTracker.Fail(shutdownStatus);
                }
                m_Renderer.reset();
            }

            if (m_RunMode.m_bShowProjectBrowser)
                (void)m_DebugUI.UnregisterPanel(m_BrowserHandle);
            if (m_PanelRegistry != nullptr)
            {
                m_PanelRegistry->Unregister(m_DebugUI);
                m_PanelRegistry.reset();
            }

            ANT_LOG(LogAntEditor, Display, "AntEditor shutdown complete");
            if (!m_RunMode.m_PlaySmokeScene)
            {
                FinalizeRenderSmoke(bRendererWasInitialized, bTonemapSupported);
            }
            UninstallDiagnosticsReportHandler();
        }

        [[nodiscard]] const Ant::Status& GetFinalStatus() const noexcept
        {
            return m_FinalStatus;
        }

        Ant::Application::NativeWindowMessageResult OnRawWindowMessage(
            Ant::Application::EngineLoop&,
            Ant::Application::IWindow&,
            void* nativeWindowHandle,
            std::uint32_t message,
            std::uintptr_t wParam,
            std::intptr_t lParam) override
        {
            if (m_Renderer == nullptr)
            {
                return Ant::Application::NativeWindowMessageResult::Unhandled();
            }

            std::intptr_t result = 0;
            if (!m_Renderer->HandleRawWindowMessage(
                    nativeWindowHandle,
                    message,
                    wParam,
                    lParam,
                    result))
            {
                return Ant::Application::NativeWindowMessageResult::Unhandled();
            }

            return Ant::Application::NativeWindowMessageResult::Handled(result);
        }

        void OnWindowResize(
            Ant::Application::EngineLoop&,
            Ant::Application::IWindow&,
            std::uint32_t width,
            std::uint32_t height) override
        {
            if (m_Renderer != nullptr && !m_RunMode.m_bSmokeResize)
            {
                m_Renderer->Resize(width, height);
            }
        }

    private:
        static std::filesystem::path PathFromUtf8(std::string_view text)
        {
            return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(text.data()), text.size()));
        }

        void UpdateRecoverySnapshot()
        {
            const auto now = std::chrono::steady_clock::now();
            if (now < m_NextRecoveryCheck) return;
            m_NextRecoveryCheck = now + std::chrono::minutes(2);
            const auto& doc = m_Context.GetDocument();
            const auto revision = m_Context.GetWorld().GetMutationRevision();
            if (!doc.IsDirty() || (doc.GetSceneId() == m_RecoveryScene && revision == m_RecoveryRevision)) return;
            const auto saved = m_Context.GetDocument().WriteRecovery();
            if (saved)
            {
                m_RecoveryScene = doc.GetSceneId();
                m_RecoveryRevision = revision;
            }
            else ANT_LOG(LogAntEditor, Error, "Recovery snapshot failed: {}", saved.GetError());
        }

        Ant::Status ValidateResizeSmoke() const
        {
            ANT_CHECK(m_Renderer != nullptr);
            const std::uint64_t suspendedFrames = m_Renderer->GetSuspendedFrameCount();
            const std::uint64_t appliedResizes = m_Renderer->GetAppliedResizeCount();
            const std::uint64_t presentedFrames = m_Renderer->GetCompletedFrameCount();
            const bool bSuccess =
                suspendedFrames == 2 && appliedResizes == 2 && presentedFrames == 4;
            if (!bSuccess)
            {
                ANT_LOG(
                    LogAntEditor,
                    Error,
                    "ResizeRecoveryResult program=AntEditor success=false suspended={} applied={} presented={}",
                    suspendedFrames,
                    appliedResizes,
                    presentedFrames);
                return Ant::Status::Failure("AntEditor resize smoke counters did not match");
            }
            ANT_LOG(
                LogAntEditor,
                Display,
                "ResizeRecoveryResult program=AntEditor success=true suspended={} applied={} presented={}",
                suspendedFrames,
                appliedResizes,
                presentedFrames);
            return Ant::Status::Success();
        }

        void TickScenePlayback(Ant::Application::EngineLoop& loop)
        {
            if (!m_PanelRegistry)
            {
                return;
            }

            const auto report = [this]
            {
                const auto& status = m_PanelRegistry->GetScenePlayStatus();
                if (m_LastPlayPhase == status.m_Phase)
                {
                    return;
                }
                m_LastPlayPhase = status.m_Phase;
                if (status.m_Phase == EditorScenePlayPhase::Failed)
                {
                    ANT_LOG(LogAntEditor, Error, "Scene play phase={}: {}",
                        ScenePlayPhaseName(status.m_Phase), status.m_Message);
                }
                else
                {
                    ANT_LOG(LogAntEditor, Display, "Scene play phase={}: {}",
                        ScenePlayPhaseName(status.m_Phase), status.m_Message);
                }
                if (!m_RunMode.m_PlaySmokeScene && !status.m_TaskId.IsZero() &&
                    (status.m_Phase == EditorScenePlayPhase::Completed || status.m_Phase == EditorScenePlayPhase::Failed ||
                     status.m_Phase == EditorScenePlayPhase::Canceled))
                    std::cout << (status.m_PackageOnly?"AntEditorPackageResult ":"AntEditorPlayResult ") << m_ScenePlayback.DescribeResult(status) << '\n';
            };

            report();
            if (m_PanelRegistry->TakeScenePlayCancel())
            {
                m_ScenePlayback.Cancel();
                m_PanelRegistry->SetScenePlayStatus(m_ScenePlayback.GetStatus());
                report();
            }
            if (const auto request = m_PanelRegistry->TakeScenePlayRequest())
            {
                const bool smoke = m_RunMode.m_PlaySmokeScene.has_value();
                m_ScenePlayback.Start(*request,
                    smoke ? Ant::RHI::RHIBackendType::Null : m_RunMode.m_RHIBackend,
                    smoke ? 2u : 0u, !smoke && m_RunMode.m_bRequireRHIValidation);
                m_PanelRegistry->SetScenePlayStatus(m_ScenePlayback.GetStatus());
                report();
            }
            m_ScenePlayback.Poll();
            if (m_PanelRegistry->GetScenePlayStatus().m_Phase == EditorScenePlayPhase::Cooking ||
                m_PanelRegistry->GetScenePlayStatus().m_Phase == EditorScenePlayPhase::Running)
            {
                const auto phase = m_ScenePlayback.GetStatus().m_Phase;
                if (m_RunMode.m_PlaySmokeScene && std::chrono::steady_clock::now() >= m_PlaySmokeDeadline &&
                    (phase == EditorScenePlayPhase::Cooking || phase == EditorScenePlayPhase::Running))
                {
                    m_ScenePlayback.AbortSmoke();
                }
                if (m_PanelRegistry->GetScenePlayStatus().m_Phase != m_ScenePlayback.GetStatus().m_Phase)
                {
                    m_PanelRegistry->SetScenePlayStatus(m_ScenePlayback.GetStatus());
                    report();
                }
            }

            if (m_RunMode.m_PlaySmokeScene)
            {
                const auto& status = m_PanelRegistry->GetScenePlayStatus();
                if (status.m_Phase == EditorScenePlayPhase::Completed || status.m_Phase == EditorScenePlayPhase::Failed)
                {
                    std::cout << (status.m_PackageOnly?"AntEditorPackageResult ":"AntEditorPlayResult ") << m_ScenePlayback.DescribeResult(status) << '\n';
                    if (status.m_Phase == EditorScenePlayPhase::Failed)
                    {
                        m_FinalStatus = Ant::Status::Failure(status.m_Message);
                    }
                    loop.RequestExit();
                }
                else
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                }
            }
        }

        [[nodiscard]] bool IsRenderSmoke() const noexcept
        {
            return m_RunMode.m_bSmokeRender || m_RunMode.m_bSmokeResize;
        }

        Ant::Status UpdateComparison()
        {
            auto& state=m_Context.m_Comparison;
            auto& lighting=m_Context.GetLightingPreview();
            const auto id=m_Context.GetDocument().GetSceneId();
            const auto frame=m_Renderer->GetCompletedFrameCount();
            const bool automatic=m_RunMode.m_ReferenceLighting && frame==m_RunMode.m_MaxFrames/2;
            if(automatic) state.pending=EditorComparison::Request::Capture;
            if(state.pending==EditorComparison::Request::Discard || (state.frame && state.scene!=id))
            {
                m_Renderer->ReleaseEditorReference();
                state={};
            }
            if(std::exchange(state.pending,EditorComparison::Request::None)!=EditorComparison::Request::Capture)
                return Ant::Status::Success();
            const auto source=m_Renderer->GetLastEditorViewportCaptureSource();
            const auto& asset=m_Context.AssetViewer();
            const auto ready=source.m_Texture && source.m_Frame==frame && !asset.Texture() &&
                !m_Context.IsPlaying() && !m_Context.Timeline().Output();
            const auto status=ready?m_Renderer->PinEditorReference():
                Ant::Status::Failure("Capture a reference in an active 3D viewport");
            if(!status)
            {
                if(automatic) return status;
                m_Context.m_CaptureError=status.GetError();
                return Ant::Status::Success();
            }
            state.frame=frame;
            state.scene=id;
            state.split=.5f;
            state.visible=true;
            state.dragging=false;
            state.label=asset.Active()?asset.Entry().m_DisplayName:lighting.m_Preset;
            if(automatic && !lighting.SelectPreset(*m_RunMode.m_LightingPreset))
                return Ant::Status::Failure("Could not activate comparison lighting");
            return Ant::Status::Success();
        }

        Ant::Status AdvancePlayCheck(std::uint64_t frames)
        {
            // Exercise the same asynchronous request, activation and stop as
            // F5 and Esc. No synthetic input or changes to project sources.
            if (!frames)
            {
                m_AssetCheckRevision=m_Context.GetWorld().GetMutationRevision();
                m_AssetCheckSelection=m_Context.GetDocument().GetSelectedActorIds();
                m_AssetCheckLoaded=m_Context.GetAssetManager().GetLoadedCount();
                m_PlayCheckNext=24;
            }
            if (m_Context.IsPlaying())
            {
                if (++m_PlayCheckFrames>=60)
                {
                    m_Context.StopPlay();
                    m_PlayCheckFrames=0;
                    m_PlayCheckRestore=true;
                }
            }
            else if (!m_Context.PreparingViewportPlay() && frames>=m_PlayCheckNext && m_PlayChecks<3)
            {
                ANT_LOG(LogAntEditor,Display,"PlayCheck request={} frame={}",m_PlayChecks+1,frames+1);
                return m_Context.RequestViewportPlay();
            }
            return Ant::Status::Success();
        }

        Ant::Status CheckPlayRestore(std::uint64_t frames)
        {
            if (std::exchange(m_PlayCheckRestore,false))
            {
                if (m_Context.IsPlaying() || m_Context.PreparingViewportPlay() ||
                    m_Context.GetWorld().GetMutationRevision()!=m_AssetCheckRevision ||
                    m_Context.GetDocument().GetSelectedActorIds()!=m_AssetCheckSelection ||
                    m_Context.GetDocument().IsDirty() || m_Context.GetAssetManager().GetLoadedCount()!=m_AssetCheckLoaded)
                    return Ant::Status::Failure("Play changed the authoring world, selection or loaded assets");
                ++m_PlayChecks;
                m_PlayCheckNext=frames+24;
                ANT_LOG(LogAntEditor,Display,"PlayCheck restored={} frame={} assets={}",
                    m_PlayChecks,frames+1,m_AssetCheckLoaded);
            }
            if (frames+1>=m_RunMode.m_MaxFrames && m_PlayChecks!=3)
                return Ant::Status::Failure("Play check did not finish three cycles");
            return Ant::Status::Success();
        }

        Ant::Status AdvanceAssetCheck(std::uint64_t frames)
        {
            // Exercise the production world switch and acquisition lifetime
            // without sending input or ever writing to the inspected project.
            constexpr auto interval=AntEditorRunMode::AssetCycleFrames;
            const auto& schedule=m_RunMode.m_AssetCycle;
            auto& doc=m_Context.GetDocument();
            auto& viewer=m_Context.AssetViewer();
            if(frames==0)
            {
                m_AssetCheckRevision=m_Context.GetWorld().GetMutationRevision();
                m_AssetCheckSelection=doc.GetSelectedActorIds();
                m_AssetCheckLoaded=m_Context.GetAssetManager().GetLoadedCount();
                return Ant::Status::Success();
            }
            // Optionally leave the level active after the first full check.
            // This gives light probes and temporal history time to converge.
            if(m_RunMode.m_AssetCycleOnce && frames/interval>=schedule.size()+2)
            {
                if(viewer.Active() || m_Context.GetWorld().GetMutationRevision()!=m_AssetCheckRevision ||
                   doc.GetSelectedActorIds()!=m_AssetCheckSelection ||
                   m_Context.GetAssetManager().GetLoadedCount()!=m_AssetCheckLoaded)
                    return Ant::Status::Failure("Level state changed after preview restoration");
                return Ant::Status::Success();
            }
            const auto step=(frames/interval)%(schedule.size()+1);
            if(frames%interval==0)
            {
                if(step==0) viewer.RequestClose();
                else viewer.Request(schedule[step-1]);
            }
            if(frames%interval==1 && step!=0)
            {
                if(!viewer.Active() || viewer.Entry().m_AssetPathText!=schedule[step-1])
                    return Ant::Status::Failure("The requested preview did not open");
                viewer.m_Turntable=true;
                if(viewer.Mesh() && viewer.Mesh()->GetSkeleton() && !viewer.Mesh()->GetSkeleton()->m_Clips.empty())
                {
                    if(auto status=viewer.Sample(0,0);!status) return status;
                    viewer.m_Animate=true;
                }
            }
            if(frames%interval==interval-1)
            {
                const auto source=m_Renderer->GetLastEditorViewportCaptureSource();
                const bool textured=viewer.Active() && viewer.Texture();
                const auto* stats=m_Renderer->GetLastSceneRenderStats();
                if(viewer.Active()!=(step!=0) || (!textured && !source.m_Texture) ||
                   (step && !textured && (!stats || stats->m_PrimitiveCount<1 || stats->m_SelectionDraws)))
                    return Ant::Status::Failure("Asset viewer render target or geometry mismatch");
                if(m_Context.GetWorld().GetMutationRevision()!=m_AssetCheckRevision ||
                   doc.GetSelectedActorIds()!=m_AssetCheckSelection ||
                   (!step && m_Context.GetAssetManager().GetLoadedCount()!=m_AssetCheckLoaded))
                    return Ant::Status::Failure("Inspecting assets changed level data, selection or residency");
                ANT_LOG(LogAntEditor,Display,"AssetCheck frame={} step={} level={} assets={}",
                    frames,step,step==0,m_Context.GetAssetManager().GetLoadedCount());
            }
            return Ant::Status::Success();
        }

        bool m_SequenceComplete=false;
        Ant::Status CaptureSequenceFrame()
        {
#if defined(_WIN32)
            auto& timeline=m_Context.Timeline();
            const auto source=m_Renderer->GetLastEditorViewportCaptureSource();
            if(!source.m_Texture || source.m_Texture->GetDesc().m_Format!=Ant::RHI::Format::B8G8R8A8Unorm)
                return Ant::Status::Failure("No sequence viewport is available");
            try
            {
                const auto destination=timeline.Output()->m_Directory;
                const auto image=Ant::D3D12::ReadbackTexturePixels(*source.m_Texture);
                auto status=timeline.ExportFrame(image.m_Width,image.m_Height,image.m_RowPitchInBytes,
                                                   std::as_bytes(std::span(image.m_Pixels)));
                if(status && !timeline.Output())
                {
                    const auto folder=destination.u8string();
                    ANT_LOG(LogAntEditor,Display,"Sequence exported {}",std::string(folder.begin(),folder.end()));
                    m_Context.m_CaptureNotice="Export finished in Saved/Sequences";
                    m_SequenceComplete=true;
                }
                return status;
            }
            catch(const std::exception& error){return Ant::Status::Failure(error.what());}
#else
            return Ant::Status::Failure("Sequence capture requires D3D12 on Windows");
#endif
        }

        Ant::Status CapturePng(ViewportCapture purpose)
        {
#if defined(_WIN32)
            const auto source=m_Renderer->GetLastEditorViewportCaptureSource();
            if(!source.m_Texture || source.m_Texture->GetDesc().m_Format!=Ant::RHI::Format::B8G8R8A8Unorm)
                return Ant::Status::Failure("No rendered level viewport is available");
            try
            {
                const auto image=Ant::D3D12::ReadbackTexturePixels(*source.m_Texture);
                const auto saved=SaveEditorCapture(m_Context.GetProjectContext().GetProjectRoot(),purpose,
                    image.m_Width,image.m_Height,image.m_RowPitchInBytes,std::as_bytes(std::span(image.m_Pixels)));
                if(!saved) return Ant::Status::Failure(saved.GetError());
                if(purpose!=ViewportCapture::ProjectPreview)
                    m_Context.m_CaptureNotice=purpose==ViewportCapture::ProjectCover ?
                        "Project cover updated" : "Screenshot saved in Saved/Screenshots";
                const auto path=saved.GetValue().u8string();
                ANT_LOG(LogAntEditor,Display,"Saved viewport image {}",std::string(path.begin(),path.end()));
                return Ant::Status::Success();
            }
            catch(const std::exception& error) {return Ant::Status::Failure(error.what());}
#else
            (void)purpose;
            return Ant::Status::Failure("Editor screenshots require Windows and D3D12");
#endif
        }

        Ant::Status CaptureEditorViewport()
        {
#if defined(_WIN32)
            if (!m_Renderer)
                return Ant::Status::Failure("The editor viewport renderer is unavailable");
            const auto source = m_Renderer->GetLastEditorViewportCaptureSource();
            if (!source.m_Texture || source.m_Texture->GetDesc().m_Format != Ant::RHI::Format::B8G8R8A8Unorm)
                return Ant::Status::Failure("No completed BGRA8 editor viewport is available");

            try
            {
                const auto image = Ant::D3D12::ReadbackTexturePixels(*source.m_Texture);
                const auto stats = Ant::Program::WriteBgra8Ppm(PathFromUtf8(*m_RunMode.m_ViewportCapture), image);
                const auto projectFile = m_Context.GetProjectContext().GetProjectFile().u8string();
                using Ant::Json::Value;
                const auto capture = Ant::Json::Write(Value::FromObject({
                    {"target", Value::FromString("editorViewport")},
                    {"frame", Value::FromUInt64(source.m_Frame)},
                    {"projectFile", Value::FromString(std::string(projectFile.begin(), projectFile.end()))},
                    {"file", Value::FromString(*m_RunMode.m_ViewportCapture)},
                    {"width", Value::FromUInt64(image.m_Width)}, {"height", Value::FromUInt64(image.m_Height)},
                    {"pixelsDifferentFromFirst", Value::FromUInt64(stats.m_PixelsDifferentFromFirst)},
                }), false);
                ANT_LOG(LogAntEditor, Display, "AntEditorViewportCapture {}", capture);
                if (m_RunMode.m_bCaptureFrameReport && !source.m_FrameReport.empty())
                {
                    ANT_LOG(LogAntEditor, Display, "AntRenderFrameReport {}", source.m_FrameReport);
                    m_bViewportFrameReportEmitted = true;
                }
                return Ant::Status::Success();
            }
            catch (const std::exception& error)
            {
                return Ant::Status::Failure(error.what());
            }
#else
            return Ant::Status::Failure("Editor viewport capture requires Windows and D3D12");
#endif
        }

        void FinalizeRenderSmoke(bool bRendererWasInitialized, bool bTonemapSupported)
        {
            if (!IsRenderSmoke() && bRendererWasInitialized && m_RunMode.m_MaxFrames > 0)
            {
                const auto& summary = m_RenderSmokeTracker.GetSummary();
                ANT_LOG(LogAntEditor, Display, "Project scene rendered frames={} presented={} draws={} passes={}",
                    summary.m_Frames, summary.m_Presented, summary.m_Draws, summary.m_Passes);
            }
            if (!IsRenderSmoke() || m_bSmokeResultEmitted)
            {
                m_FinalStatus = m_RenderSmokeTracker.GetStatus();
                return;
            }
            m_bSmokeResultEmitted = true;

            if (!bRendererWasInitialized)
            {
                m_RenderSmokeTracker.Fail(Ant::Status::Failure(
                    "render smoke renderer did not initialize"));
            }

            const std::uint64_t expectedFrames = m_RunMode.m_bSmokeResize
                ? (m_RunMode.m_MaxFrames >= 2 ? m_RunMode.m_MaxFrames - 2 : 0)
                : m_RunMode.m_MaxFrames;
            const Ant::Render::RenderDrawCounts expectedDrawCounts{
                .m_Surface = expectedFrames * 2,
                .m_Shadow = 0,
                .m_Composite = bTonemapSupported ? expectedFrames : 0,
            };
            const std::uint64_t expectedPasses = expectedFrames *
                (1u + (m_RunMode.m_bEnableDebugUI ? 1u : 0u) + (bTonemapSupported ? 1u : 0u));
            (void)m_RenderSmokeTracker.Validate(
                expectedFrames,
                expectedFrames,
                expectedDrawCounts.m_Surface + expectedDrawCounts.m_Composite,
                expectedPasses,
                expectedDrawCounts);

            m_FinalStatus = m_RenderSmokeTracker.GetStatus();
            const Ant::Render::RenderSmokeSummary& summary =
                m_RenderSmokeTracker.GetSummary();
            if (m_FinalStatus)
            {
                ANT_LOG(
                    LogAntEditor,
                    Display,
                    "SmokeResult program=AntEditor success=true frames={} presented={} draws={} passes={}",
                    summary.m_Frames,
                    summary.m_Presented,
                    summary.m_Draws,
                    summary.m_Passes);
            }
            else
            {
                ANT_LOG(
                    LogAntEditor,
                    Error,
                    "SmokeResult program=AntEditor success=false frames={} presented={} draws={} passes={}",
                    summary.m_Frames,
                    summary.m_Presented,
                    summary.m_Draws,
                    summary.m_Passes);
            }
        }

        void InstallDiagnosticsReportHandler()
        {
            if (m_bDiagnosticsReportHandlerInstalled)
            {
                return;
            }

            m_PreviousDiagnosticsReportHandler =
                Ant::Core::Debug::GetDiagnosticsReportHandler();
            {
                std::scoped_lock lock(DiagnosticsReportBridge::g_Mutex);
                DiagnosticsReportBridge::g_ActiveModel = &m_Context.GetDiagnosticsModel();
                DiagnosticsReportBridge::g_PreviousHandler = m_PreviousDiagnosticsReportHandler;
            }
            Ant::Core::Debug::SetDiagnosticsReportHandler(
                &DiagnosticsReportBridge::HandleAntEditorDiagnosticsReport);
            m_bDiagnosticsReportHandlerInstalled = true;
        }

        void UninstallDiagnosticsReportHandler()
        {
            if (!m_bDiagnosticsReportHandlerInstalled)
            {
                return;
            }

            Ant::Core::Debug::SetDiagnosticsReportHandler(m_PreviousDiagnosticsReportHandler);
            {
                std::scoped_lock lock(DiagnosticsReportBridge::g_Mutex);
                if (DiagnosticsReportBridge::g_ActiveModel == &m_Context.GetDiagnosticsModel())
                {
                    DiagnosticsReportBridge::g_ActiveModel = nullptr;
                    DiagnosticsReportBridge::g_PreviousHandler = nullptr;
                }
            }
            m_PreviousDiagnosticsReportHandler = nullptr;
            m_bDiagnosticsReportHandlerInstalled = false;
        }

        Ant::Status InitRenderer(Ant::Application::EngineLoop& loop)
        {
            Ant::Application::IWindow* mainWindow = loop.GetMainWindow();
            if (mainWindow == nullptr)
            {
                ANT_LOG(LogAntEditor, Error, "Cannot initialize renderer without a main window");
                return Ant::Status::Failure("Cannot initialize renderer without a main window");
            }

            m_Context.m_Performance.m_Startup.reset();
            if (m_Startup && !m_RunMode.m_bShowProjectBrowser)
                m_Startup->beginRenderer=StartupClock::now();
            m_Context.m_Comparison={};
            m_Renderer = Ant::MakeUnique<Ant::Render::FirstLightRenderer>();
            Ant::Render::FirstLightRendererDesc rendererDesc;
            if(m_RunMode.m_EditorHz) m_Context.m_Performance.m_FrameLimit=m_RunMode.m_EditorHz;
            rendererDesc.m_bEnableVSync=m_Context.m_Performance.m_FrameLimit==0;
            try
            {
                auto& preview = m_Context.GetLightingPreview();
                preview = {};
                m_PlayLighting=m_StudioLighting=m_ComparingLight=false;
                if (!m_RunMode.m_bShowProjectBrowser)
                {
                    rendererDesc.m_RenderSettings=preview.LoadProject(m_Context.GetProjectContext().GetProjectRoot());
                    if(m_RunMode.m_LightingPreset)
                    {
                        if(!preview.SelectPreset(*m_RunMode.m_LightingPreset))
                            return Ant::Status::Failure("Unknown lighting preset: "+*m_RunMode.m_LightingPreset);
                        if(m_RunMode.m_ReferenceLighting && !preview.SelectPreset(*m_RunMode.m_ReferenceLighting))
                            return Ant::Status::Failure("Unknown reference preset: "+*m_RunMode.m_ReferenceLighting);
                        rendererDesc.m_RenderSettings.m_Lighting=preview.m_Lighting;
                    }
                }
                if(m_RunMode.m_ScreenAntialiasing)
                    rendererDesc.m_RenderSettings.m_ScreenAntialiasing=*m_RunMode.m_ScreenAntialiasing;
            }
            catch (const std::exception& error)
            {
                return Ant::Status::Failure(error.what());
            }
            rendererDesc.m_bEnableDebugLayer = m_RunMode.m_bRequireRHIValidation;
            rendererDesc.m_bRequireRHIValidation = m_RunMode.m_bRequireRHIValidation;
            rendererDesc.m_Backend = m_RunMode.m_RHIBackend;
            auto& target=m_WelcomeContext?*m_WelcomeContext:m_Context;
            rendererDesc.m_World = &target.GetViewportWorld();
            rendererDesc.m_bReuseProgramPipelines=m_RunMode.m_bReusePipelines;
            rendererDesc.m_ProjectShaderRoot = m_Context.GetProjectContext().GetProjectRoot();
            if (m_RunMode.m_UsePipelineLibrary && !rendererDesc.m_ProjectShaderRoot.empty())
            {
                const auto& root = rendererDesc.m_ProjectShaderRoot;
                const auto folder = root / "Saved/DerivedData/Pipelines";
                const auto cache = Ant::Project::NormalizeProjectPath(folder);
                if (!cache.empty() && cache == folder.lexically_normal() &&
                    Ant::Project::IsPathInsideDirectory(cache, root))
                    rendererDesc.m_PipelineLibraryDirectory = cache;
            }
            rendererDesc.m_BuildProjectShaders = [](const auto& projectRoot, const auto& shaderDirectory)
            {
                return Ant::Render::BuildProjectShaderPack(projectRoot, shaderDirectory, shaderDirectory);
            };
            rendererDesc.m_bCaptureFrameReport = m_RunMode.m_bCaptureFrameReport;
            rendererDesc.m_ReportFromFrame=m_RunMode.m_MaxFrames;
            rendererDesc.m_BeforePresent = [this](std::uint64_t, Ant::RHI::IRHISwapChain& swapChain)
            {
                // Charge work against this frame's deadline, including asset
                // activation. Never sleep an entire frame before a slow build.
                if(m_Pacer)
                {
                    const auto sample=m_Pacer->Align();
                    m_PacingMs=std::chrono::duration<double,std::milli>(sample.m_Resume-sample.m_Ready).count();
                }
#if defined(_WIN32)
                if(m_RunMode.m_LoadingCapture && m_Opening.Active() && !m_LoadCaptured)
                {
                    const auto info=m_Opening.Progress();
                    if((info.seconds>.6 && info.loaded>0) || m_ReadyShown || m_BrowserFrames+2>=m_RunMode.m_MaxFrames)
                    {
                        const auto image=Ant::D3D12::ReadbackBackBufferPixels(swapChain);
                        const auto stats=Ant::Program::WriteBgra8Ppm(PathFromUtf8(*m_RunMode.m_LoadingCapture),image);
                        m_LoadCaptured=stats.m_PixelsDifferentFromFirst>0;
                    }
                }
                if(!m_RunMode.m_WindowCapture || ++m_WindowFrames!=m_RunMode.m_MaxFrames) return;
                const auto image=Ant::D3D12::ReadbackBackBufferPixels(swapChain);
                (void)Ant::Program::WriteBgra8Ppm(PathFromUtf8(*m_RunMode.m_WindowCapture),image);
#else
                (void)swapChain;
#endif
            };
            rendererDesc.m_AssetManager = &target.GetViewportAssetResolver();
            rendererDesc.m_bEditorAssetPreview=m_Context.IsInspectingAsset() && !m_Context.AssetViewer().InLevel();
            rendererDesc.m_bWarmVirtualPreviews=m_RunMode.m_WarmVirtualPreviews;
            rendererDesc.m_bShareEditorResources=m_RunMode.m_ShareEditorResources;
            rendererDesc.m_bSharePlayGeometry=m_RunMode.m_bEnableDebugUI && !m_RunMode.m_bShowProjectBrowser &&
                m_RunMode.m_RetainLevel && m_RunMode.m_ShareEditorResources;
            rendererDesc.m_bBatchEditorPipelines=m_RunMode.m_bEnableDebugUI;
            rendererDesc.m_DebugUIIniFilename = "AntEditorDebugUI.ini";
            if (m_RunMode.m_bEnableDebugUI)
            {
                rendererDesc.m_DebugUI = &m_DebugUI;
            }
            rendererDesc.m_ClearColor = Ant::RHI::ClearColor(0.01f, 0.01f, 0.01f, 1.0f);
            if (m_RunMode.m_SmokeFailureStage.has_value())
            {
                const Ant::Render::FirstLightFrameStage failureStage =
                    *m_RunMode.m_SmokeFailureStage;
                rendererDesc.m_FrameStageHook =
                    [failureStage](Ant::Render::FirstLightFrameStage stage)
                    {
                        if (stage != failureStage)
                        {
                            return Ant::Status::Success();
                        }
                        return Ant::Status::Failure(
                            "injected smoke failure stage=" +
                            std::string(Ant::Render::GetFirstLightFrameStageToken(stage)));
                    };
            }
            if (!m_Renderer->Init(*mainWindow, rendererDesc))
            {
                ANT_LOG(LogAntEditor, Error, "Failed to initialize first-light renderer");
                m_Renderer.reset();
                return Ant::Status::Failure("Failed to initialize first-light renderer");
            }
            if(m_RunMode.m_UIScale) m_Context.m_Appearance.scale=*m_RunMode.m_UIScale;
            if(m_RunMode.m_Theme) m_Context.m_Appearance.theme=*m_RunMode.m_Theme;
            if(m_RunMode.m_Accent) m_Context.m_Appearance.accent=*m_RunMode.m_Accent;
            if(m_WelcomeContext) m_WelcomeContext->m_Appearance=m_Context.m_Appearance;
            if (m_RunMode.m_bEnableDebugUI) m_ProjectBrowser.ConfigureFonts(m_RunMode.m_bShowProjectBrowser);
            if (!m_RunMode.m_bShowProjectBrowser)
            {
                m_Context.EnableStartupGeometryReads(false);
                m_RenderProject = m_Context.GetProjectContext().GetProjectFile();
                m_ProjectBrowser.Remember(m_RenderProject);
            }
            if (m_Startup && !m_RunMode.m_bShowProjectBrowser)
                m_Startup->ready=StartupClock::now();
            m_bRendererInitialized = true;
            return Ant::Status::Success();
        }

        using StartupClock=std::chrono::steady_clock;
        struct StartupSample
        {
            StartupClock::time_point request=StartupClock::now(), beginRenderer{}, ready{};
            bool browser=false;
        };
        std::optional<StartupSample> m_Startup;

        // Use disjoint wall-clock spans. The launcher may render many loading
        // frames before the level replaces it. Only a presented level counts.
        void ReportStartup(StartupClock::time_point draw)
        {
            const auto end=StartupClock::now();
            const auto& s=*m_Startup;
            const auto ms=[](auto from,auto to) {
                return std::chrono::duration<double,std::milli>(to-from).count();
            };
            m_Context.m_Performance.m_Startup=EditorPerformance::Startup{
                ms(s.request,s.beginRenderer),ms(s.beginRenderer,s.ready),ms(s.ready,draw),ms(draw,end),s.browser};
            ANT_LOG(LogAntEditor,Display,
                "Editor startup mode={} projectMs={:.3f} rendererMs={:.3f} prepareMs={:.3f} firstDrawMs={:.3f} totalMs={:.3f}",
                s.browser?"browser":"direct",ms(s.request,s.beginRenderer),ms(s.beginRenderer,s.ready),
                ms(s.ready,draw),ms(draw,end),ms(s.request,end));
            m_Startup.reset();
        }

        std::optional<Ant::Game::RuntimeFramePacer> m_Pacer;
        double m_PacingMs=-1;
        std::uint32_t m_ActiveLimit=0;
        std::filesystem::path m_RenderProject;
        AntEditorRunMode m_RunMode;
        bool m_bViewportCaptureAttempted = false;
        bool m_bViewportFrameReportEmitted = false;
        bool m_StudioLighting=false, m_ComparingLight=false, m_PlayLighting=false;
        EditorScenePlayback m_ScenePlayback;
        EditorScenePlayPhase m_LastPlayPhase = EditorScenePlayPhase::Idle;
        std::chrono::steady_clock::time_point m_PlaySmokeDeadline;
        std::uint64_t m_PlayCheckNext=0;
        unsigned m_PlayChecks=0,m_PlayCheckFrames=0;
        bool m_PlayCheckRestore=false;
        std::uint64_t m_AssetCheckRevision=0;
        std::size_t m_AssetCheckLoaded=0;
        std::vector<Ant::Scene::SceneObjectId> m_AssetCheckSelection;
        Ant::Application::CloseRequestId m_PendingClose;
        std::chrono::steady_clock::time_point m_NextRecoveryCheck = std::chrono::steady_clock::now() + std::chrono::minutes(2);
        std::optional<std::chrono::steady_clock::time_point> m_PreviewDeadline;
        std::chrono::steady_clock::time_point m_NextShaderRefresh = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        std::string m_LastShaderLoadError;
        Ant::Guid m_RecoveryScene;
        std::uint64_t m_RecoveryRevision = 0;
        EditorContext m_Context;
        Ant::UniquePtr<EditorContext> m_WelcomeContext;
        EditorProjectLoad m_Opening;
        std::uint32_t m_LoadFrames=0;
        bool m_ReadyShown=false,m_LoadCaptured=false;
        EditorProjectBrowser& m_ProjectBrowser = m_Context.GetProjectBrowser();
        Ant::DebugUI::DebugUIPanelHandle m_BrowserHandle = 0;
        std::uint32_t m_BrowserFrames = 0;
        std::uint32_t m_WindowFrames = 0;
        Ant::DebugUI::DebugUISystem m_DebugUI;
        Ant::UniquePtr<EditorPanelRegistry> m_PanelRegistry;
        Ant::UniquePtr<Ant::Render::FirstLightRenderer> m_Renderer;
        Ant::Render::RenderSmokeTracker m_RenderSmokeTracker;
        Ant::Status m_FinalStatus = Ant::Status::Success();
        std::uint32_t m_ResizeSmokeFrame = 0;
        Ant::Core::Debug::DiagnosticsReportHandler m_PreviousDiagnosticsReportHandler = nullptr;
        bool m_bDiagnosticsReportHandlerInstalled = false;
        bool m_bRendererInitialized = false;
        bool m_bSmokeResultEmitted = false;
    };
}
