#pragma once

#include "FirstLightRenderer.h"
#include "RHIDevice.h"

#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

#ifndef ANT_DEFAULT_PROJECT_FILE
#define ANT_DEFAULT_PROJECT_FILE "tests/Fixtures/SampleProject/Sample.antproject"
#endif

namespace Ant::Sandbox
{
    struct SandboxRunMode
    {
        bool m_bEnableRenderer = true;
        bool m_bEnableDebugUI = false;
        bool m_bEnableDynamicScene = false;
        bool m_bSmokeRender = false;
        bool m_bSmokeResize = false;
        bool m_bSmokeNormalProof = false;
        bool m_bRequireRHIValidation = false;
        Ant::RHI::RHIBackendType m_RHIBackend = Ant::RHI::RHIBackendType::Default;
        std::optional<Ant::Render::FirstLightFrameStage> m_SmokeFailureStage;
        std::uint32_t m_MaxFrames = 0;
        std::string m_ErrorMessage;
        std::string m_LogCommands;
        std::string m_ProjectFile = ANT_DEFAULT_PROJECT_FILE;
        std::string m_CapturePath =
            "out/validation/foundation-closure/nonuniform-normal.ppm";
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

    inline std::string ResolveProjectArgument(int argc, char** argv)
    {
        constexpr std::string_view Prefix = "--project=";
        for (int index = 1; index < argc; ++index)
        {
            const std::string_view argument(argv[index]);
            if (argument == "--project")
            {
                if (index + 1 >= argc)
                {
                    return {};
                }
                const std::string_view value(argv[index + 1]);
                return value.empty() || value.starts_with("--") ? std::string{} : std::string(value);
            }
            if (argument.starts_with(Prefix))
            {
                return std::string(argument.substr(Prefix.size()));
            }
        }
        return ANT_DEFAULT_PROJECT_FILE;
    }

    inline std::string ResolveCaptureArgument(int argc, char** argv)
    {
        constexpr std::string_view Prefix = "--capture=";
        for (int index = 1; index < argc; ++index)
        {
            const std::string_view argument(argv[index]);
            if (argument == "--capture")
            {
                if (index + 1 >= argc)
                {
                    return {};
                }
                const std::string_view value(argv[index + 1]);
                return value.empty() || value.starts_with("--") ? std::string{} : std::string(value);
            }
            if (argument.starts_with(Prefix))
            {
                return std::string(argument.substr(Prefix.size()));
            }
        }
        return "out/validation/foundation-closure/nonuniform-normal.ppm";
    }

    inline void ResolveSmokeFailureStageArgument(
        int argc,
        char** argv,
        bool bSmokeRender,
        SandboxRunMode& mode)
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

    inline SandboxRunMode ResolveSandboxRunMode(int argc, char** argv)
    {
        const bool bSmoke = HasArgument(argc, argv, "--smoke");
        const bool bSmokeRender = HasArgument(argc, argv, "--smoke-render");
        const bool bSmokeResize = HasArgument(argc, argv, "--smoke-resize");
        const bool bSmokeNormalProof = HasArgument(argc, argv, "--smoke-normal-proof");
        const bool bStressRender = HasArgument(argc, argv, "--stress-render");
        const bool bDebugUI = HasArgument(argc, argv, "--debug-ui");

        SandboxRunMode mode;
        mode.m_bEnableRenderer =
            !bSmokeNormalProof && (!bSmoke || bSmokeRender || bSmokeResize || bStressRender);
        mode.m_bEnableDynamicScene = bSmokeRender || bSmokeResize || bStressRender;
        mode.m_bSmokeRender = bSmokeRender;
        mode.m_bSmokeResize = bSmokeResize;
        mode.m_bSmokeNormalProof = bSmokeNormalProof;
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
            mode.m_bEnableRenderer &&
            bDebugUI &&
            mode.m_RHIBackend != Ant::RHI::RHIBackendType::Null;
        const std::uint32_t defaultMaxFrames = bSmokeNormalProof
            ? 1u
            : (bStressRender
                ? 16u
                : (bSmokeResize ? 6u : ((bSmoke || bSmokeRender) ? 3u : 0u)));
        mode.m_MaxFrames = ResolveMaxFramesArgument(argc, argv, defaultMaxFrames);
        mode.m_LogCommands = ResolveLogCommandsArgument(argc, argv);
        mode.m_ProjectFile = ResolveProjectArgument(argc, argv);
        mode.m_CapturePath = ResolveCaptureArgument(argc, argv);
        return mode;
    }
}
