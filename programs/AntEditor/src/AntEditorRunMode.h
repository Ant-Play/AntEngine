#pragma once

#include "EditorPanelRegistry.h"
#include "EditorPlacement.h"
#include "EditorAssetViewer.h"
#include "EditorAppearance.h"
#include "EditorSequence.h"
#include <algorithm>
#include "FirstLightRenderer.h"
#include "RHIDevice.h"

#include <charconv>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace Ant::Editor
{
    struct AntEditorRunMode
    {
        bool m_bEnableRenderer = true;
        bool m_bEnableDebugUI = true;
        bool m_bSmokeRender = false;
        bool m_bSmokeResize = false;
        bool m_bCaptureFrameReport = false;
        bool m_bRequireRHIValidation = false;
        Ant::RHI::RHIBackendType m_RHIBackend = Ant::RHI::RHIBackendType::Default;
        std::optional<Ant::Render::FirstLightFrameStage> m_SmokeFailureStage;
        std::uint32_t m_MaxFrames = 0;
        std::string m_ErrorMessage;
        std::string m_LogCommands;
        std::string m_ProjectFile;
        bool m_bShowProjectBrowser = false;
        bool m_bPackageLevel=false,m_bPerformance=false;
        int m_PerformancePage=0;
        std::optional<std::string> m_ProfileFile;
        std::uint32_t m_EditorHz=0;
        std::optional<int> m_UIScale,m_Theme,m_Accent;
        bool m_bRenderHidden = false;
        EditorWorkspaceStart m_Workspace;
        std::vector<std::string> m_SelectActors;
        std::optional<std::string> m_InspectAsset;
        std::optional<MaterialShape> m_StudioShape;
        std::optional<StudioLight> m_StudioPreset;
        std::vector<std::string> m_AssetTabs;
        bool m_MaterialGraph=false,m_MaterialLevel=false,m_NativeTexture=false;
        std::optional<std::string> m_LightingPreset,m_ReferenceLighting;
        bool m_Timeline=false,m_PlaySequence=false,m_PlayInViewport=false,m_CheckPlayCycles=false;
        std::optional<int> m_SequenceFrame;
        std::optional<std::pair<int,int>> m_SequenceExport;
        std::optional<bool> m_ExportMovie;
        std::optional<SequenceOutputSize> m_SequenceSize;
        std::vector<std::string> m_AssetCycle;
        bool m_AssetCycleOnce=false,m_Isolate=false,m_SoloLight=false;
        static constexpr std::uint32_t AssetCycleFrames=20;
        std::optional<std::string> m_BrowseProjects;
        bool m_bCaptureCover=false,m_bCapturePreview=false;
        bool m_bScreenshot=false;
        bool m_WaitForPreviews=false,m_RetainLevel=true,m_WarmVirtualPreviews=true;
        bool m_PacePreviewPublication=true,m_UsePipelineLibrary=true,m_ShareEditorResources=true;
        bool m_bReusePipelines=true,m_ReuseEditorDepth=true,m_CompareEditorDepth=false;
        bool m_bExplicitWindowSize = false;
        std::uint32_t m_WindowWidth=1280, m_WindowHeight=720;
        std::optional<std::string> m_WindowCapture,m_LoadingCapture;
        std::optional<std::string> m_StartupSmokeProject;
        std::optional<std::string> m_SceneCommands;
        std::optional<std::string> m_PlaySmokeScene;
        std::optional<std::string> m_ViewportCapture;
        std::optional<Ant::Render::ScreenAntialiasing> m_ScreenAntialiasing;

        [[nodiscard]] bool ShowWindow() const noexcept
        {
            return !m_bRenderHidden && m_bEnableRenderer && !m_bSmokeRender && !m_bSmokeResize && !m_PlaySmokeScene;
        }
    };

    inline bool HasArgument(int argc, char** argv, std::string_view argument)
    {
        for (int index = 1; index < argc; ++index)
        {
            if (std::string_view(argv[index]) == argument)
            {
                return true;
            }
        }

        return false;
    }

    inline std::uint32_t ResolveMaxFramesArgument(
        int argc,
        char** argv,
        std::uint32_t fallback)
    {
        constexpr std::string_view prefix="--max-frames=";
        for (int index = 1; index < argc; ++index)
        {
            const std::string_view option(argv[index]);
            std::string_view text;
            if(option=="--max-frames" && index+1<argc) text=argv[index+1];
            else if(option.starts_with(prefix)) text=option.substr(prefix.size());
            else continue;
            std::uint32_t value = fallback;
            const std::from_chars_result result =
                std::from_chars(text.data(), text.data() + text.size(), value);
            if (result.ec == std::errc{} && result.ptr == text.data() + text.size())
            {
                return value;
            }
        }

        return fallback;
    }

    inline std::string ResolveLogCommandsArgument(int argc, char** argv)
    {
        constexpr std::string_view Prefix = "--log-cmds=";
        for (int index = 1; index < argc; ++index)
        {
            const std::string_view argument(argv[index]);
            if (argument == "--log-cmds" && index + 1 < argc)
            {
                return std::string(argv[index + 1]);
            }
            if (argument.starts_with(Prefix))
            {
                return std::string(argument.substr(Prefix.size()));
            }
        }

        return {};
    }

    inline std::optional<std::string> ResolveProjectArgument(int argc, char** argv)
    {
        constexpr std::string_view Prefix = "--project=";
        for (int index = 1; index < argc; ++index)
        {
            const std::string_view argument(argv[index]);
            if (argument == "--project")
            {
                if (index + 1 >= argc)
                {
                    return std::string{};
                }
                const std::string_view value(argv[index + 1]);
                return value.empty() || value.starts_with("--") ? std::string{} : std::string(value);
            }
            if (argument.starts_with(Prefix))
            {
                return std::string(argument.substr(Prefix.size()));
            }
        }

        return std::nullopt;
    }

    inline void ResolveSmokeFailureStageArgument(
        int argc,
        char** argv,
        bool bSmokeRender,
        AntEditorRunMode& mode)
    {
        constexpr std::string_view Prefix = "--smoke-fail-stage=";
        for (int index = 1; index < argc; ++index)
        {
            const std::string_view argument(argv[index]);
            if (argument != "--smoke-fail-stage" && !argument.starts_with(Prefix))
            {
                continue;
            }
            if (!bSmokeRender)
            {
                mode.m_ErrorMessage = "--smoke-fail-stage requires --smoke-render";
                return;
            }
            if (argument == "--smoke-fail-stage")
            {
                mode.m_ErrorMessage = "--smoke-fail-stage requires a value";
                return;
            }

            const std::string_view token = argument.substr(Prefix.size());
            mode.m_SmokeFailureStage = Ant::Render::ParseFirstLightFrameStage(token);
            if (!mode.m_SmokeFailureStage.has_value())
            {
                mode.m_ErrorMessage = token.empty()
                    ? "--smoke-fail-stage requires a value"
                    : "Unknown --smoke-fail-stage value: " + std::string(token);
            }
            return;
        }
    }

    inline AntEditorRunMode ResolveAntEditorRunMode(int argc, char** argv)
    {
        const bool bSmoke = HasArgument(argc, argv, "--smoke");
        const bool bSmokeRender = HasArgument(argc, argv, "--smoke-render");
        const bool bSmokeResize = HasArgument(argc, argv, "--smoke-resize");

        AntEditorRunMode mode;
        mode.m_bEnableRenderer = !bSmoke || bSmokeRender || bSmokeResize;
        mode.m_bSmokeRender = bSmokeRender;
        mode.m_bSmokeResize = bSmokeResize;
        mode.m_bCaptureFrameReport = HasArgument(argc,argv,"--frame-report");
        ResolveSmokeFailureStageArgument(argc, argv, bSmokeRender, mode);
        mode.m_bRequireRHIValidation =
            HasArgument(argc, argv, "--rhi-validation=required");
        if (HasArgument(argc, argv, "--rhi=null"))
        {
            mode.m_RHIBackend = Ant::RHI::RHIBackendType::Null;
        }
        else if (HasArgument(argc, argv, "--rhi=d3d12"))
        {
            mode.m_RHIBackend = Ant::RHI::RHIBackendType::D3D12;
        }
        mode.m_bEnableDebugUI =
            mode.m_RHIBackend != Ant::RHI::RHIBackendType::Null;
        mode.m_MaxFrames = ResolveMaxFramesArgument(
            argc,
            argv,
            bSmokeResize ? 6u : ((bSmoke || bSmokeRender) ? 3u : 0u));
        mode.m_LogCommands = ResolveLogCommandsArgument(argc, argv);
        const auto project = ResolveProjectArgument(argc, argv);
        if (project) mode.m_ProjectFile = *project;
#if defined(ANT_EDITOR_SMOKE_PROJECT)
        else if (bSmoke || bSmokeRender || bSmokeResize) mode.m_ProjectFile = ANT_EDITOR_SMOKE_PROJECT;
#endif
        mode.m_bRenderHidden = HasArgument(argc, argv, "--render-hidden");
        mode.m_Workspace.m_MotionPath=HasArgument(argc,argv,"--motion-path");
        mode.m_Timeline=HasArgument(argc,argv,"--timeline") || mode.m_Workspace.m_MotionPath;
        mode.m_PlaySequence=HasArgument(argc,argv,"--play-sequence");
        mode.m_PlayInViewport=HasArgument(argc,argv,"--play-in-viewport");
        mode.m_CheckPlayCycles=HasArgument(argc,argv,"--smoke-play-cycle");
        mode.m_SoloLight=HasArgument(argc,argv,"--solo-light");
        mode.m_Workspace.m_ShowLights=HasArgument(argc,argv,"--light-mixer");
        mode.m_Workspace.m_LightingPanel=mode.m_Workspace.m_ShowLights || HasArgument(argc,argv,"--lighting");
        mode.m_Workspace.m_Immersive = HasArgument(argc,argv,"--immersive");
        mode.m_Workspace.m_ContentDrawer = HasArgument(argc,argv,"--content-drawer");
        mode.m_Workspace.m_Section = HasArgument(argc,argv,"--section-view");
        mode.m_Workspace.m_QuadView = mode.m_Workspace.m_Section || HasArgument(argc,argv,"--quad-view");
        mode.m_Workspace.m_FrameSelection = HasArgument(argc,argv,"--frame-selection");
        mode.m_bCaptureCover=HasArgument(argc,argv,"--capture-cover");
        mode.m_bCapturePreview=HasArgument(argc,argv,"--cache-preview");
        mode.m_bScreenshot=HasArgument(argc,argv,"--screenshot");
        mode.m_bReusePipelines=!HasArgument(argc,argv,"--no-pipeline-cache");
        mode.m_UsePipelineLibrary=mode.m_bReusePipelines && !HasArgument(argc,argv,"--no-pipeline-library");
        bool viewSpecified=false;
        constexpr std::string_view sizePrefix = "--window-size=";
        constexpr std::string_view windowCapture = "--window-capture=";
        constexpr std::string_view startupSmoke = "--smoke-open-project=";
        constexpr std::string_view prefix = "--scene-commands=";
        constexpr std::string_view playSmokePrefix = "--smoke-play-saved=";
        constexpr std::string_view packagePrefix = "--package-level=";
        mode.m_Workspace.m_PackagePanel=HasArgument(argc,argv,"--package-panel");
        mode.m_bPerformance=HasArgument(argc,argv,"--performance");
        mode.m_ReuseEditorDepth=!HasArgument(argc,argv,"--no-editor-shadow-cache");
        mode.m_CompareEditorDepth=HasArgument(argc,argv,"--compare-editor-shadows");
        mode.m_Isolate=HasArgument(argc,argv,"--isolate");
        mode.m_AssetCycleOnce=HasArgument(argc,argv,"--smoke-asset-once");
        mode.m_WaitForPreviews=HasArgument(argc,argv,"--wait-for-previews");
        mode.m_RetainLevel=!HasArgument(argc,argv,"--no-editor-level-cache");
        mode.m_ShareEditorResources=!HasArgument(argc,argv,"--no-preview-resource-sharing");
        mode.m_WarmVirtualPreviews=!HasArgument(argc,argv,"--no-editor-pipeline-warmup");
        mode.m_PacePreviewPublication=!HasArgument(argc,argv,"--no-editor-preview-pacing");
        constexpr std::string_view capturePrefix = "--viewport-capture=";
        constexpr std::string_view aaPrefix = "--aa=";
        for (int index = 1; index < argc; ++index)
        {
            const std::string_view arg(argv[index]);
            constexpr std::string_view pagePrefix="--performance=";
            if(arg.starts_with(pagePrefix))
            {
                const auto page=arg.substr(pagePrefix.size());
                if(mode.m_bPerformance ||
                    (page!="frame" && page!="cpu" && page!="resources" && page!="loading"))
                {
                    mode.m_ErrorMessage="Choose one performance page (frame, cpu, resources, loading)";
                    return mode;
                }
                mode.m_bPerformance=true;
                mode.m_PerformancePage=page=="cpu"?1:page=="resources"?2:page=="loading"?3:0;
                continue;
            }
            constexpr std::string_view browse="--browse-projects=";
            if (arg.starts_with(browse) || arg=="--browse-projects")
            {
                if(mode.m_BrowseProjects || arg.size()<=browse.size())
                {
                    mode.m_ErrorMessage="Use one --browse-projects=directory";
                    return mode;
                }
                mode.m_BrowseProjects.emplace(arg.substr(browse.size()));
                continue;
            }
            constexpr std::string_view probe="--smoke-asset=";
            if(arg.starts_with(probe) || arg=="--smoke-asset")
            {
                if(arg.size()<=probe.size())
                {
                    mode.m_ErrorMessage="Asset checks require a project asset path";
                    return mode;
                }
                mode.m_AssetCycle.emplace_back(arg.substr(probe.size()));
                continue;
            }
            constexpr std::string_view graph="--references=";
            if(arg.starts_with(graph) || arg=="--references")
            {
                if(!mode.m_Workspace.m_References.empty() || !arg.starts_with("--references=asset://") ||
                   arg.find('/',graph.size()+8)==std::string_view::npos)
                {
                    mode.m_ErrorMessage="Use one --references=asset://Root/Path";
                    return mode;
                }
                mode.m_Workspace.m_References=arg.substr(graph.size());
                continue;
            }
            if(arg=="--sequence-format" || arg.starts_with("--sequence-format="))
            {
                if(mode.m_ExportMovie || (arg!="--sequence-format=mp4" && arg!="--sequence-format=png"))
                {
                    mode.m_ErrorMessage="Use one --sequence-format=mp4|png option";
                    return mode;
                }
                mode.m_ExportMovie=arg=="--sequence-format=mp4";
                continue;
            }
            constexpr std::string_view exportPrefix="--export-sequence=";
            if(arg.starts_with(exportPrefix) || arg=="--export-sequence")
            {
                const auto text=arg.substr(std::min(exportPrefix.size(),arg.size()));
                const auto split=text.find(':');
                int first=0,last=0;
                const auto number=[](std::string_view s,int& out){
                    const auto end=s.data()+s.size();
                    const auto read=std::from_chars(s.data(),end,out);
                    return read.ec==std::errc{} && read.ptr==end && out>=0 && out<=216000;
                };
                if(mode.m_SequenceExport || split==std::string_view::npos ||
                   !number(text.substr(0,split),first) || !number(text.substr(split+1),last) || last<first)
                {
                    mode.m_ErrorMessage="Use --export-sequence=first:last";
                    return mode;
                }
                mode.m_SequenceExport=std::pair{first,last};
                mode.m_Timeline=true;
                continue;
            }
            constexpr std::string_view sequence="--sequence-frame=";
            if(arg.starts_with(sequence) || arg=="--sequence-frame")
            {
                const auto text=arg.substr(std::min(sequence.size(),arg.size()));
                int frame=0;
                const auto parsed=std::from_chars(text.data(),text.data()+text.size(),frame);
                if(mode.m_SequenceFrame || parsed.ec!=std::errc{} || parsed.ptr!=text.data()+text.size() || frame<0)
                {
                    mode.m_ErrorMessage="Use a single --sequence-frame=N with a non-negative frame";
                    return mode;
                }
                mode.m_SequenceFrame=frame;
                continue;
            }
            if(arg=="--preferences" || arg.starts_with("--preferences="))
            {
                const int page=arg=="--preferences" || arg=="--preferences=appearance"?0:
                    arg=="--preferences=viewport"?1:arg=="--preferences=shortcuts"?2:-1;
                if(page<0 || mode.m_Workspace.m_Preferences)
                {
                    mode.m_ErrorMessage="Use one --preferences=appearance|viewport|shortcuts option";
                    return mode;
                }
                mode.m_Workspace.m_Preferences=page;
                continue;
            }
            constexpr std::string_view uiScale="--ui-scale=";
            if(arg.starts_with(uiScale) || arg=="--ui-scale")
            {
                int value=-1;
                const auto text=arg.substr(std::min(uiScale.size(),arg.size()));
                const auto end=text.data()+text.size();
                const auto parsed=std::from_chars(text.data(),end,value);
                if(mode.m_UIScale || parsed.ec!=std::errc{} || parsed.ptr!=end ||
                   !EditorAppearance::SupportsScale(value))
                {
                    mode.m_ErrorMessage="Use one supported --ui-scale percentage, or 0 for Windows";
                    return mode;
                }
                mode.m_UIScale=value;
                continue;
            }
            if(arg.starts_with("--theme=") || arg=="--theme" || arg.starts_with("--accent=") || arg=="--accent")
            {
                const bool theme=arg.starts_with("--theme");
                auto& chosen=theme?mode.m_Theme:mode.m_Accent;
                const auto& choices=theme?std::span<const std::string_view>(EditorAppearance::Themes):
                    std::span<const std::string_view>(EditorAppearance::Accents);
                const auto start=arg.find('=');
                const auto item=start==arg.npos?arg:arg.substr(start+1);
                const auto it=std::ranges::find_if(choices,[&](auto s){
                    return std::ranges::equal(s,item,[](char a,char b){
                        return a==b || (a>='A' && a<='Z' && a-'A'+'a'==b);
                    });
                });
                if(chosen || it==choices.end())
                {
                    mode.m_ErrorMessage=theme?"Choose --theme=graphite|midnight|contrast":
                        "Choose --accent=blue|teal|violet|orange|rose";
                    return mode;
                }
                chosen=static_cast<int>(it-choices.begin());
                continue;
            }
            constexpr std::string_view reference="--compare-lighting=";
            if(arg.starts_with(reference) || arg=="--compare-lighting")
            {
                if(mode.m_ReferenceLighting || arg.size()<=reference.size())
                {
                    mode.m_ErrorMessage="Use one --compare-lighting=Name";
                    return mode;
                }
                mode.m_ReferenceLighting.emplace(arg.substr(reference.size()));
                continue;
            }
            constexpr std::string_view lighting="--lighting-preset=";
            if(arg.starts_with(lighting) || arg=="--lighting-preset")
            {
                if(mode.m_LightingPreset || arg.size()<=lighting.size())
                {
                    mode.m_ErrorMessage="Use one --lighting-preset=Name";
                    return mode;
                }
                mode.m_LightingPreset.emplace(arg.substr(lighting.size()));
                continue;
            }
            constexpr std::string_view frameLimit="--editor-fps=";
            if(arg.starts_with(frameLimit) || arg=="--editor-fps")
            {
                const auto text=arg.substr(std::min(arg.size(),frameLimit.size()));
                std::uint32_t hz=0;
                const auto read=std::from_chars(text.data(),text.data()+text.size(),hz);
                if(mode.m_EditorHz || read.ec!=std::errc{} || read.ptr!=text.data()+text.size() || hz<15 || hz>240)
                {
                    mode.m_ErrorMessage="Use a single --editor-fps=15..240";
                    return mode;
                }
                mode.m_EditorHz=hz;
            }
            constexpr std::string_view profile="--editor-profile=";
            if(arg.starts_with(profile) || arg=="--editor-profile")
            {
                if(mode.m_ProfileFile || arg.size()<=profile.size() || !arg.ends_with(".csv"))
                {
                    mode.m_ErrorMessage="Specify one --editor-profile=<new .csv file>";
                    return mode;
                }
                mode.m_ProfileFile=std::string(arg.substr(profile.size()));
            }
            constexpr std::string_view paint="--paint-material=";
            if(arg.starts_with(paint) || arg=="--paint-material")
            {
                if(!mode.m_Workspace.m_PaintAsset.empty() || arg.size()<=paint.size())
                {
                    mode.m_ErrorMessage="Use one --paint-material=asset://Game/Surface.antmat";
                    return mode;
                }
                mode.m_Workspace.m_PaintAsset=std::string(arg.substr(paint.size()));
            }
            if(arg=="--studio-shape" || arg.starts_with("--studio-shape="))
            {
                const int shape=arg=="--studio-shape=sphere"?0:arg=="--studio-shape=box"?1:
                    arg=="--studio-shape=cylinder"?2:arg=="--studio-shape=plane"?3:arg=="--studio-shape=selected"?4:-1;
                if(shape<0 || mode.m_StudioShape) mode.m_ErrorMessage="Use one --studio-shape=sphere|box|cylinder|plane|selected option";
                else mode.m_StudioShape=MaterialShape(shape);
                continue;
            }
            if(arg=="--studio-light" || arg.starts_with("--studio-light="))
            {
                const int rig=arg=="--studio-light=neutral"?0:arg=="--studio-light=soft"?1:
                    arg=="--studio-light=warm"?2:arg=="--studio-light=cool"?3:-1;
                if(rig<0 || mode.m_StudioPreset) mode.m_ErrorMessage="Use one --studio-light=neutral|soft|warm|cool option";
                else mode.m_StudioPreset=StudioLight(rig);
                continue;
            }
            if(arg=="--pilot-camera" || arg.starts_with("--pilot-camera="))
            {
                const int format=arg=="--pilot-camera"?0:arg=="--pilot-camera=16:9"?1:
                    arg=="--pilot-camera=2.39:1"?2:arg=="--pilot-camera=4:3"?3:
                    arg=="--pilot-camera=1:1"?4:arg=="--pilot-camera=9:16"?5:-1;
                if(format<0 || mode.m_Workspace.m_PilotFormat)
                    mode.m_ErrorMessage="Use one --pilot-camera[=16:9|2.39:1|4:3|1:1|9:16] option";
                else mode.m_Workspace.m_PilotFormat=static_cast<unsigned>(format);
            }
            if(arg=="--show-grid" || arg=="--hide-grid")
            {
                if(mode.m_Workspace.m_Grid) mode.m_ErrorMessage="Choose one viewport grid setting";
                mode.m_Workspace.m_Grid=arg=="--show-grid";
                continue;
            }
            constexpr std::string_view stamp="--place-preview=";
            if(arg.starts_with(stamp) || arg=="--place-preview")
            {
                if(!mode.m_Workspace.m_StampTool.empty() || arg.size()<=stamp.size() ||
                    std::ranges::none_of(PlacementTools(),[&](const auto& item){return arg.substr(stamp.size())==item.name;}))
                {
                    mode.m_ErrorMessage="Choose one placement tool for --place-preview";
                    return mode;
                }
                mode.m_Workspace.m_StampTool=std::string(arg.substr(stamp.size()));
                continue;
            }
            constexpr std::string_view quick="--quick-find=";
            if(arg.starts_with(quick) || arg=="--quick-find")
            {
                if(!mode.m_Workspace.m_QuickQuery.empty() || arg.size()<=quick.size() || arg.size()-quick.size()>191)
                {
                    mode.m_ErrorMessage="Use one --quick-find expression of up to 191 bytes";
                    return mode;
                }
                mode.m_Workspace.m_QuickQuery=std::string(arg.substr(quick.size()));
            }
            constexpr std::string_view hierarchy="--filter-actors=";
            if(arg.starts_with(hierarchy) || arg=="--filter-actors")
            {
                if(!mode.m_Workspace.m_ActorFilter.empty() || arg.size()<=hierarchy.size() || arg.size()-hierarchy.size()>255)
                {
                    mode.m_ErrorMessage="Use one --filter-actors expression of up to 255 bytes";
                    return mode;
                }
                mode.m_Workspace.m_ActorFilter=std::string(arg.substr(hierarchy.size()));
                continue;
            }
            constexpr std::string_view search="--filter-content=";
            if(arg.starts_with(search) || arg=="--filter-content")
            {
                if(!mode.m_Workspace.m_ContentFilter.empty() || arg.size()<=search.size() || arg.size()-search.size()>255)
                {
                    mode.m_ErrorMessage="Use one --filter-content=expression of up to 255 bytes";
                    return mode;
                }
                mode.m_Workspace.m_ContentFilter=std::string(arg.substr(search.size()));
                mode.m_Workspace.m_ContentDrawer=true;
            }
            constexpr std::string_view tab="--asset-tab=";
            if(arg.starts_with(tab) || arg=="--asset-tab")
            {
                if(arg.size()<=tab.size() || mode.m_AssetTabs.size()>=32)
                {
                    mode.m_ErrorMessage="Use --asset-tab=asset://Game/Path for up to 32 initial asset tabs";
                    return mode;
                }
                mode.m_AssetTabs.emplace_back(arg.substr(tab.size()));
            }
            constexpr std::string_view inspect="--inspect-asset=";
            if (arg.starts_with(inspect) || arg=="--inspect-asset")
            {
                if (mode.m_InspectAsset || arg.size()<=inspect.size())
                {
                    mode.m_ErrorMessage="Use one --inspect-asset=asset://Root/Path";
                    return mode;
                }
                mode.m_InspectAsset.emplace(arg.substr(inspect.size()));
                continue;
            }
            constexpr std::string_view selectActor="--select-actor=";
            if (arg.starts_with(selectActor) || arg=="--select-actor")
            {
                if (arg.size()<=selectActor.size())
                {
                    mode.m_ErrorMessage="--select-actor requires a non-empty actor label or ID";
                    return mode;
                }
                mode.m_SelectActors.emplace_back(arg.substr(selectActor.size()));
                continue;
            }
            if (arg.starts_with("--layout=") || arg=="--layout")
            {
                auto& layout=mode.m_Workspace.m_Layout;
                if (!layout && arg=="--layout=level") layout=EditorLayout::Level;
                else if (!layout && arg=="--layout=build") layout=EditorLayout::Build;
                else if (!layout && arg=="--layout=placement") layout=EditorLayout::Placement;
                else if (!layout && arg=="--layout=content") layout=EditorLayout::Content;
                else
                {
                    mode.m_ErrorMessage="Use one --layout=level|build|placement|content";
                    return mode;
                }
                continue;
            }
            if (arg.starts_with("--view=") || arg=="--view")
            {
                constexpr std::string_view names[]={"perspective","top","bottom","front","back","left","right"};
                const auto name=arg=="--view" ? std::string_view{} : arg.substr(7);
                int projectionIndex=0;
                for (auto item : names)
                {
                    if (name==item) break;
                    ++projectionIndex;
                }
                if(viewSpecified || projectionIndex>static_cast<int>(EditorProjection::Right))
                {
                    mode.m_ErrorMessage="Use one --view=perspective|top|bottom|front|back|left|right";
                    return mode;
                }
                mode.m_Workspace.m_Projection=static_cast<EditorProjection>(projectionIndex);
                viewSpecified=true;
                continue;
            }
            constexpr std::string_view sequenceSizePrefix="--sequence-size=";
            const bool sequenceSize=arg.starts_with(sequenceSizePrefix) || arg=="--sequence-size";
            if (arg.starts_with(sizePrefix) || arg=="--window-size" || sequenceSize)
            {
                const auto dimensionsPrefix=sequenceSize?sequenceSizePrefix:sizePrefix;
                const auto value=arg.substr(std::min(dimensionsPrefix.size(),arg.size()));
                const auto split=value.find('x');
                const auto parse=[](std::string_view text, std::uint32_t& field) {
                    const auto end=text.data()+text.size();
                    const auto result=std::from_chars(text.data(),end,field);
                    return result.ec==std::errc{} && result.ptr==end;
                };
                if(sequenceSize)
                {
                    SequenceOutputSize size;
                    if(mode.m_SequenceSize || split==value.npos || !parse(value.substr(0,split),size.m_Width) ||
                       !parse(value.substr(split+1),size.m_Height) || !size.Supported(false))
                    {
                        mode.m_ErrorMessage="Use one --sequence-size=WIDTHxHEIGHT with 128 to 3840 per side and at most 3840 x 2160 pixels in total";
                        return mode;
                    }
                    mode.m_SequenceSize=size;
                    continue;
                }
                if(mode.m_bExplicitWindowSize || split==value.npos || !parse(value.substr(0,split),mode.m_WindowWidth) ||
                   !parse(value.substr(split+1),mode.m_WindowHeight) || mode.m_WindowWidth<800 ||
                   mode.m_WindowHeight<480 || mode.m_WindowWidth>7680 || mode.m_WindowHeight>4320)
                {
                    mode.m_ErrorMessage="Use one --window-size=WIDTHxHEIGHT between 800x480 and 7680x4320";
                    return mode;
                }
                mode.m_bExplicitWindowSize=true;
                continue;
            }
            constexpr std::string_view loadingCapture="--loading-capture=";
            if(arg.starts_with(loadingCapture) || arg=="--loading-capture")
            {
                if(mode.m_LoadingCapture || arg.size()<=loadingCapture.size())
                {
                    mode.m_ErrorMessage="Specify a single loading capture path";
                    return mode;
                }
                mode.m_LoadingCapture=std::string(arg.substr(loadingCapture.size()));
                continue;
            }
            if (arg.starts_with(windowCapture) || arg.starts_with(startupSmoke))
            {
                const bool capture = arg.starts_with(windowCapture);
                auto& output = capture ? mode.m_WindowCapture : mode.m_StartupSmokeProject;
                const auto value = arg.substr(capture ? windowCapture.size() : startupSmoke.size());
                if (value.empty() || output)
                {
                    mode.m_ErrorMessage = "Specify a single nonempty capture or smoke project path";
                    break;
                }
                output.emplace(value);
                continue;
            }
            if (arg == "--aa" || arg.starts_with(aaPrefix))
            {
                if (mode.m_ScreenAntialiasing || !arg.starts_with(aaPrefix))
                {
                    mode.m_ErrorMessage = "Specify --aa=off or --aa=spatial once";
                    break;
                }
                mode.m_ScreenAntialiasing = Ant::Render::ParseScreenAntialiasing(arg.substr(aaPrefix.size()));
                if (!mode.m_ScreenAntialiasing)
                {
                    mode.m_ErrorMessage = "--aa needs off or spatial";
                    break;
                }
                continue;
            }
            if (arg == "--viewport-capture" || arg.starts_with(capturePrefix))
            {
                if (mode.m_ViewportCapture || !arg.starts_with(capturePrefix) || arg.size() == capturePrefix.size())
                {
                    mode.m_ErrorMessage = "Specify --viewport-capture=<file.ppm> once";
                    break;
                }
                mode.m_ViewportCapture.emplace(arg.substr(capturePrefix.size()));
                continue;
            }
            if(arg=="--package-level" || arg.starts_with(packagePrefix))
            {
                if(mode.m_PlaySmokeScene || arg.size()<=packagePrefix.size())
                {
                    mode.m_ErrorMessage="Specify --package-level=<saved-scene-file> once";
                    break;
                }
                mode.m_PlaySmokeScene.emplace(arg.substr(packagePrefix.size()));
                mode.m_bPackageLevel=true;
                continue;
            }
            if (arg == "--smoke-play-saved" || arg.starts_with(playSmokePrefix))
            {
                if (mode.m_PlaySmokeScene || !arg.starts_with(playSmokePrefix) || arg.size() == playSmokePrefix.size())
                {
                    mode.m_ErrorMessage = "Specify --smoke-play-saved=<scene-file> once";
                    break;
                }
                mode.m_PlaySmokeScene.emplace(arg.substr(playSmokePrefix.size()));
                continue;
            }
            if (arg != "--scene-commands" && !arg.starts_with(prefix)) continue;
            if (mode.m_SceneCommands)
            {
                mode.m_ErrorMessage = "Specify --scene-commands once";
                break;
            }
            std::string_view file;
            if (arg.starts_with(prefix)) file = arg.substr(prefix.size());
            else if (index + 1 < argc && !std::string_view(argv[index + 1]).starts_with("--")) file = argv[++index];
            mode.m_SceneCommands.emplace(file);
            if (file.empty()) mode.m_ErrorMessage = "--scene-commands requires a JSON file";
            else if (bSmoke || bSmokeRender || bSmokeResize || !mode.m_LogCommands.empty())
                mode.m_ErrorMessage = "--scene-commands cannot be combined with smoke modes or --log-cmds";
            mode.m_bEnableRenderer = false;
            mode.m_bEnableDebugUI = false;
        }
        if(mode.m_bPackageLevel && !project)
            mode.m_ErrorMessage="--package-level requires --project";
        if (mode.m_PlaySmokeScene)
        {
            if (bSmoke || bSmokeRender || bSmokeResize || mode.m_SceneCommands)
            {
                mode.m_ErrorMessage = "--smoke-play-saved cannot be combined with other editor smoke or scene command modes";
            }
            mode.m_bEnableRenderer = false;
            mode.m_bEnableDebugUI = false;
            mode.m_MaxFrames = 0;
        }
        if (mode.m_ViewportCapture && mode.m_ErrorMessage.empty() &&
            (!mode.m_bEnableRenderer || !mode.m_bEnableDebugUI ||
                mode.m_RHIBackend != Ant::RHI::RHIBackendType::D3D12 || mode.m_MaxFrames == 0))
        {
            mode.m_ErrorMessage = "--viewport-capture requires a rendered editor viewport, --rhi=d3d12 and a positive --max-frames";
        }
        mode.m_bShowProjectBrowser = !project && !bSmoke && !bSmokeRender && !bSmokeResize &&
            !mode.m_SceneCommands && !mode.m_PlaySmokeScene && mode.m_bEnableDebugUI &&
            !HasArgument(argc, argv, "--smoke-play-viewport");
        mode.m_MaterialGraph=HasArgument(argc,argv,"--material-graph");
        mode.m_MaterialLevel=HasArgument(argc,argv,"--material-in-level");
        mode.m_NativeTexture=HasArgument(argc,argv,"--texture-native");
        if((mode.m_bPerformance || mode.m_ProfileFile || mode.m_EditorHz) &&
            (!project || !mode.m_bEnableDebugUI || !mode.m_bEnableRenderer ||
             mode.m_PlaySmokeScene || mode.m_SceneCommands || bSmoke || bSmokeRender || bSmokeResize))
            mode.m_ErrorMessage="Open a project in the editor to inspect performance";
        if(mode.m_ProfileFile && (!mode.m_bRenderHidden || mode.m_MaxFrames<2 || mode.m_MaxFrames>65536 ||
            mode.m_RHIBackend!=Ant::RHI::RHIBackendType::D3D12))
            mode.m_ErrorMessage="Editor CSV profiling requires a hidden D3D12 run of 2 to 65536 frames";
        if(mode.m_WaitForPreviews && (!project || !mode.m_bRenderHidden || !mode.m_bEnableDebugUI ||
            !mode.m_bEnableRenderer || mode.m_RHIBackend!=Ant::RHI::RHIBackendType::D3D12 || mode.m_MaxFrames<2 ||
            mode.m_PlaySmokeScene || mode.m_SceneCommands || bSmoke || bSmokeRender || bSmokeResize ||
            mode.m_InspectAsset || (!mode.m_AssetCycleOnce && !mode.m_AssetCycle.empty())))
            mode.m_ErrorMessage="--wait-for-previews needs a bounded hidden D3D12 level render with at least two frames";
        if(mode.m_ReferenceLighting && (!project || !mode.m_LightingPreset || !mode.m_bRenderHidden ||
            mode.m_RHIBackend!=Ant::RHI::RHIBackendType::D3D12 || mode.m_MaxFrames<60 || !mode.m_WindowCapture ||
            mode.m_Timeline || mode.m_SequenceFrame || mode.m_InspectAsset || mode.m_Workspace.m_QuadView ||
            !mode.m_AssetCycle.empty() || mode.m_bCaptureCover || mode.m_bCapturePreview || mode.m_bScreenshot))
            mode.m_ErrorMessage="--compare-lighting requires a hidden level window capture with --lighting-preset and 60 or more frames";
        if(mode.m_CompareEditorDepth && (!mode.m_ReuseEditorDepth || !mode.m_ProfileFile || mode.m_MaxFrames<120 ||
            mode.m_PlaySequence || mode.m_SequenceFrame || mode.m_SequenceExport || mode.m_InspectAsset ||
            !mode.m_AssetCycle.empty()))
            mode.m_ErrorMessage="--compare-editor-shadows requires at least 120 frames of a level CSV profile";
        if(mode.m_Workspace.m_Preferences && (!project || !mode.m_bEnableDebugUI || !mode.m_bEnableRenderer ||
            mode.m_PlaySmokeScene || mode.m_SceneCommands || mode.m_SequenceExport || mode.m_InspectAsset ||
            mode.m_Workspace.m_PackagePanel || bSmoke || bSmokeResize || bSmokeRender))
            mode.m_ErrorMessage="Open an editor project to configure preferences";
        if(mode.m_Workspace.m_ShowLights && (mode.m_InspectAsset || mode.m_SequenceFrame || mode.m_PlaySequence ||
            mode.m_Timeline || mode.m_SequenceExport || mode.m_Workspace.m_Immersive || !mode.m_bEnableRenderer))
            mode.m_ErrorMessage="Open a level to use --light-mixer";
        if(mode.m_SoloLight && (!mode.m_Workspace.m_ShowLights || mode.m_SelectActors.size()!=1))
            mode.m_ErrorMessage="Use --solo-light with --light-mixer and one --select-actor";
        if(mode.m_Workspace.m_PackagePanel && (!project || !mode.m_bEnableDebugUI || mode.m_PlaySmokeScene ||
            mode.m_InspectAsset || mode.m_Workspace.m_ContentDrawer || mode.m_SequenceExport))
            mode.m_ErrorMessage="Open an editor project to display the packaging panel";
        if(!mode.m_Workspace.m_PaintAsset.empty() && (!project || !mode.m_bEnableDebugUI || !mode.m_bEnableRenderer ||
            mode.m_PlaySmokeScene || mode.m_SceneCommands || mode.m_InspectAsset || mode.m_Workspace.m_ContentDrawer ||
            mode.m_SequenceExport || mode.m_PlaySequence || mode.m_Timeline || mode.m_SequenceFrame ||
            mode.m_Workspace.m_QuadView || !mode.m_AssetCycle.empty()))
            mode.m_ErrorMessage="Open a level to paint meshes";
        if(mode.m_Workspace.m_PilotFormat && (!project || !mode.m_bEnableDebugUI || !mode.m_bEnableRenderer ||
            mode.m_SelectActors.size()!=1 || mode.m_InspectAsset || mode.m_Workspace.m_LightingPanel ||
            mode.m_PlaySmokeScene || mode.m_Workspace.m_Projection || mode.m_Workspace.m_FrameSelection ||
            mode.m_Workspace.m_QuadView || mode.m_Timeline || mode.m_SequenceFrame || mode.m_PlaySequence ||
            mode.m_SequenceExport || !mode.m_AssetCycle.empty() || !mode.m_Workspace.m_PaintAsset.empty()))
            mode.m_ErrorMessage="Use --pilot-camera with one --select-actor camera in a level";
        if(mode.m_Isolate && (mode.m_SelectActors.empty() || mode.m_InspectAsset))
            mode.m_ErrorMessage="Use --select-actor with --isolate in a level";
        if(mode.m_Workspace.m_Grid && (!project || !mode.m_bEnableDebugUI || !mode.m_bEnableRenderer ||
            mode.m_PlaySmokeScene || mode.m_SceneCommands || mode.m_InspectAsset || bSmoke || bSmokeResize || bSmokeRender))
            mode.m_ErrorMessage="Open a level to set the viewport grid";
        if(!mode.m_Workspace.m_StampTool.empty() && (!project || !mode.m_bEnableDebugUI || !mode.m_bEnableRenderer ||
            mode.m_InspectAsset || mode.m_PlaySmokeScene || mode.m_SceneCommands || mode.m_Workspace.m_Preferences ||
            mode.m_Workspace.m_PilotFormat || mode.m_Workspace.m_QuadView || mode.m_Workspace.m_LightingPanel ||
            mode.m_Workspace.m_PackagePanel || mode.m_Workspace.m_Immersive || !mode.m_Workspace.m_PaintAsset.empty() ||
            mode.m_Timeline || mode.m_SequenceFrame || mode.m_PlaySequence || mode.m_SequenceExport ||
            mode.m_Workspace.m_ContentDrawer || !mode.m_Workspace.m_QuickQuery.empty() || bSmoke || bSmokeResize || bSmokeRender))
            mode.m_ErrorMessage="Use --place-preview in an editable level";
        if(!mode.m_Workspace.m_QuickQuery.empty() && (!project || !mode.m_bEnableDebugUI || !mode.m_bEnableRenderer ||
            mode.m_InspectAsset || mode.m_PlaySmokeScene || mode.m_SceneCommands || mode.m_Workspace.m_Preferences ||
            mode.m_Workspace.m_PackagePanel || bSmoke || bSmokeResize || bSmokeRender))
            mode.m_ErrorMessage="Open an editor project to use --quick-find";
        if(!mode.m_Workspace.m_ActorFilter.empty() &&
            (!project || !mode.m_bEnableDebugUI || mode.m_InspectAsset || mode.m_Workspace.m_LightingPanel))
            mode.m_ErrorMessage="Actor searches require an editor project with the Outliner";
        if(!mode.m_Workspace.m_ContentFilter.empty() && (!project || !mode.m_bEnableDebugUI || mode.m_InspectAsset))
            mode.m_ErrorMessage="Content filtering requires an open project and the level editor";
        if((mode.m_StudioShape || mode.m_StudioPreset) && (!mode.m_InspectAsset || mode.m_MaterialLevel ||
            (mode.m_StudioShape==MaterialShape::Selected && mode.m_SelectActors.size()!=1)))
            mode.m_ErrorMessage="Studio settings require an asset preview. Use one --select-actor for the selected mesh.";
        if(mode.m_NativeTexture && (!mode.m_InspectAsset || mode.m_MaterialGraph || mode.m_MaterialLevel ||
            mode.m_StudioShape || mode.m_StudioPreset))
            mode.m_ErrorMessage="Use --texture-native with a texture inspection";
        if(mode.m_MaterialLevel && !mode.m_InspectAsset)
            mode.m_ErrorMessage="--material-in-level requires --inspect-asset with a material";
        if(mode.m_MaterialGraph && !mode.m_InspectAsset)
            mode.m_ErrorMessage="--material-graph requires --inspect-asset with an editable base material";
        if ((!mode.m_SelectActors.empty() || !mode.m_AssetTabs.empty() || mode.m_Workspace.m_FrameSelection || mode.m_Workspace.m_QuadView || mode.m_InspectAsset ||
             mode.m_Workspace.m_LightingPanel || mode.m_LightingPreset || !mode.m_Workspace.m_References.empty()) &&
            (!project || !mode.m_bEnableDebugUI || mode.m_PlaySmokeScene || mode.m_SceneCommands ||
             bSmoke || bSmokeRender || bSmokeResize || HasArgument(argc,argv,"--smoke-play-viewport")))
            mode.m_ErrorMessage="Selection, lighting or asset inspection requires --project in editor mode";
        if(mode.m_Workspace.m_QuadView && (mode.m_InspectAsset || mode.m_Workspace.m_Immersive || mode.m_SequenceExport ||
            mode.m_SequenceFrame || mode.m_PlaySequence || mode.m_Timeline))
            mode.m_ErrorMessage="Open a level without asset inspection, immersive view or sequence preview for --quad-view";
        if(mode.m_Workspace.m_MotionPath && (mode.m_SequenceFrame || mode.m_PlaySequence || mode.m_SequenceExport ||
            mode.m_Workspace.m_FrameSelection || mode.m_Workspace.m_Immersive || mode.m_Workspace.m_PilotFormat))
            mode.m_ErrorMessage="Motion paths require the sequence edit view";
        if(mode.m_SequenceSize && !mode.m_SequenceSize->Supported(mode.m_ExportMovie.value_or(false)))
            mode.m_ErrorMessage="Choose even dimensions for MP4 sequence export";
        if((mode.m_ExportMovie || mode.m_SequenceSize) && !mode.m_SequenceExport) mode.m_ErrorMessage="Choose a frame range with --export-sequence=first:last";
        if((mode.m_PlayInViewport || mode.m_CheckPlayCycles) &&
            (!project || !mode.m_bEnableRenderer || !mode.m_bEnableDebugUI || bSmoke || bSmokeRender ||
             bSmokeResize || mode.m_PlaySmokeScene || mode.m_SceneCommands || mode.m_InspectAsset ||
             mode.m_Timeline || mode.m_PlaySequence || mode.m_SequenceFrame || mode.m_SequenceExport ||
             mode.m_Workspace.m_PilotFormat || mode.m_Workspace.m_QuadView || mode.m_Workspace.m_PackagePanel ||
             mode.m_Workspace.m_Preferences || !mode.m_AssetCycle.empty() || mode.m_ReferenceLighting ||
             mode.m_bCaptureCover || mode.m_bCapturePreview || mode.m_CompareEditorDepth))
            mode.m_ErrorMessage="--play-in-viewport requires an editor project in the level viewport";
        if(mode.m_CheckPlayCycles && (mode.m_PlayInViewport || !mode.m_bRenderHidden ||
            !mode.m_ProfileFile || mode.m_MaxFrames<320 || !mode.m_EditorHz))
            mode.m_ErrorMessage="--smoke-play-cycle requires a bounded, paced hidden level profile of at least 320 frames";
        if(mode.m_SequenceExport &&
            (!mode.m_bRenderHidden || mode.m_RHIBackend!=Ant::RHI::RHIBackendType::D3D12 ||
            mode.m_PlaySequence || mode.m_SequenceFrame || mode.m_bScreenshot || mode.m_bCapturePreview || mode.m_bCaptureCover ||
            !mode.m_Workspace.m_References.empty() || mode.m_WindowCapture || mode.m_ViewportCapture ||
            mode.m_MaxFrames<static_cast<std::uint32_t>(mode.m_SequenceExport->second-mode.m_SequenceExport->first+1+
                                                        EditorSequence::WarmupFrames)))
            mode.m_ErrorMessage="Sequence export requires a bounded hidden D3D12 run with 12 warm-up frames plus one per output";
        if((mode.m_Timeline || mode.m_SequenceFrame || mode.m_PlaySequence) &&
           (!project || !mode.m_bEnableDebugUI || !mode.m_bEnableRenderer || mode.m_InspectAsset ||
            mode.m_PlaySmokeScene || mode.m_SceneCommands || bSmoke || bSmokeRender || bSmokeResize ||
            !mode.m_AssetCycle.empty() || (mode.m_PlaySequence && mode.m_SequenceFrame)))
            mode.m_ErrorMessage="Open a project in editor mode and choose one sequence preview mode";
        if(!mode.m_Workspace.m_References.empty() && (mode.m_InspectAsset || !mode.m_AssetCycle.empty()))
            mode.m_ErrorMessage="Open the reference viewer or the asset viewer separately";
        if(mode.m_AssetCycleOnce && mode.m_AssetCycle.empty())
            mode.m_ErrorMessage="--smoke-asset-once requires a preview list";
        if (!mode.m_AssetCycle.empty() &&
            (!project || !mode.m_bRenderHidden || !mode.m_bEnableRenderer || !mode.m_bEnableDebugUI ||
             mode.m_RHIBackend!=Ant::RHI::RHIBackendType::D3D12 || mode.m_InspectAsset || mode.m_bScreenshot ||
             mode.m_bCapturePreview || mode.m_bCaptureCover || mode.m_PlaySmokeScene || mode.m_SceneCommands || bSmoke || bSmokeRender ||
             bSmokeResize || mode.m_MaxFrames<(mode.m_AssetCycle.size()+2)*AntEditorRunMode::AssetCycleFrames))
            mode.m_ErrorMessage="Asset switching needs an explicit project, bounded hidden D3D12 and 20 frames per asset plus 40";
        if (mode.m_BrowseProjects && !mode.m_bShowProjectBrowser)
            mode.m_ErrorMessage="--browse-projects requires the project browser";
        if ((mode.m_bCaptureCover || mode.m_bCapturePreview || mode.m_bScreenshot) &&
            (!project || !mode.m_bRenderHidden || !mode.m_bEnableRenderer || !mode.m_bEnableDebugUI ||
                mode.m_RHIBackend!=Ant::RHI::RHIBackendType::D3D12 || mode.m_MaxFrames<4 || mode.m_InspectAsset ||
                mode.m_PlaySmokeScene || mode.m_SceneCommands || bSmoke || bSmokeRender || bSmokeResize))
            mode.m_ErrorMessage="PNG capture requires a project, D3D12 and at least four hidden frames";
        if (mode.m_bRenderHidden && !mode.m_MaxFrames)
            mode.m_ErrorMessage = "--render-hidden requires a positive --max-frames";
        if (mode.m_WindowCapture && (!mode.m_bRenderHidden || !mode.m_bEnableRenderer ||
            mode.m_RHIBackend != Ant::RHI::RHIBackendType::D3D12))
            mode.m_ErrorMessage = "--window-capture requires a bounded hidden D3D12 window";
        if(mode.m_LoadingCapture && (!mode.m_StartupSmokeProject || !mode.m_bEnableRenderer ||
            mode.m_RHIBackend!=Ant::RHI::RHIBackendType::D3D12 || mode.m_MaxFrames<8 ||
            mode.m_LoadingCapture==mode.m_WindowCapture))
            mode.m_ErrorMessage="Use a separate --loading-capture with --smoke-open-project and at least 8 D3D12 frames";
        if (mode.m_StartupSmokeProject && (!mode.m_bShowProjectBrowser || !mode.m_bRenderHidden ||
            mode.m_MaxFrames < 4))
            mode.m_ErrorMessage = "--smoke-open-project needs a hidden project browser and at least four frames";
        return mode;
    }
}
