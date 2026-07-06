#pragma once

#include <cstdint>
#include <string_view>

namespace Ant::Sandbox
{
    struct SandboxRunMode
    {
        bool m_bEnableRenderer = true;
        bool m_bEnableDebugUI = false;
        bool m_bEnableDynamicScene = false;
        std::uint32_t m_MaxFrames = 0;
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

    inline SandboxRunMode ResolveSandboxRunMode(int argc, char** argv)
    {
        const bool bSmoke = HasArgument(argc, argv, "--smoke");
        const bool bSmokeRender = HasArgument(argc, argv, "--smoke-render");
        const bool bStressRender = HasArgument(argc, argv, "--stress-render");
        const bool bDebugUI = HasArgument(argc, argv, "--debug-ui");

        SandboxRunMode mode;
        mode.m_bEnableRenderer = !bSmoke || bSmokeRender || bStressRender;
        mode.m_bEnableDebugUI = mode.m_bEnableRenderer && bDebugUI;
        mode.m_bEnableDynamicScene = bSmokeRender || bStressRender;
        mode.m_MaxFrames = bStressRender ? 16u : ((bSmoke || bSmokeRender) ? 3u : 0u);
        return mode;
    }
}
