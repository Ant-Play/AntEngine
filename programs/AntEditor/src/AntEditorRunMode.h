#pragma once

#include "FirstLightRenderer.h"
#include "RHIDevice.h"

#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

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
        bool m_bRenderHidden = false;
        std::optional<std::string> m_WindowCapture;
        std::optional<std::string> m_StartupSmokeProject;
        std::optional<std::string> m_SceneCommands;
        std::optional<std::string> m_PlaySmokeScene;
        std::optional<std::string> m_ViewportCapture;
        std::optional<Ant::Render::ScreenAntialiasing> m_ScreenAntialiasing;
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
        for (int index = 1; index + 1 < argc; ++index)
        {
            if (std::string_view(argv[index]) != "--max-frames")
            {
                continue;
            }

            std::uint32_t value = fallback;
            const std::string_view text(argv[index + 1]);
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
        constexpr std::string_view windowCapture = "--window-capture=";
        constexpr std::string_view startupSmoke = "--smoke-open-project=";
        constexpr std::string_view prefix = "--scene-commands=";
        constexpr std::string_view playSmokePrefix = "--smoke-play-saved=";
        constexpr std::string_view capturePrefix = "--viewport-capture=";
        constexpr std::string_view aaPrefix = "--aa=";
        for (int index = 1; index < argc; ++index)
        {
            const std::string_view arg(argv[index]);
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
        if (mode.m_bRenderHidden && !mode.m_MaxFrames)
            mode.m_ErrorMessage = "--render-hidden requires a positive --max-frames";
        if (mode.m_WindowCapture && (!mode.m_bRenderHidden || !mode.m_bEnableRenderer ||
            mode.m_RHIBackend != Ant::RHI::RHIBackendType::D3D12))
            mode.m_ErrorMessage = "--window-capture requires a bounded hidden D3D12 window";
        if (mode.m_StartupSmokeProject && (!mode.m_bShowProjectBrowser || !mode.m_bRenderHidden ||
            mode.m_MaxFrames < 4))
            mode.m_ErrorMessage = "--smoke-open-project needs a hidden project browser and at least four frames";
        return mode;
    }
}
