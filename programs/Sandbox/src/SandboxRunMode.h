#pragma once

#include <cstdint>
#include <string_view>

namespace Ant::Sandbox
{
    struct SandboxRunMode
    {
        bool m_bEnableRenderer = true;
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

        SandboxRunMode mode;
        mode.m_bEnableRenderer = !bSmoke || bSmokeRender;
        mode.m_MaxFrames = (bSmoke || bSmokeRender) ? 3u : 0u;
        return mode;
    }
}
