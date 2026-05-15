#include <SandboxRunMode.h>

#include <catch_amalgamated.hpp>

namespace
{
    char* Arg(char* value)
    {
        return value;
    }
}

TEST_CASE("Sandbox starts the renderer by default", "[Sandbox]")
{
    char executable[] = "AntSandbox.exe";
    char* argv[] = {Arg(executable)};

    const Ant::Sandbox::SandboxRunMode mode = Ant::Sandbox::ResolveSandboxRunMode(1, argv);

    CHECK(mode.m_bEnableRenderer);
    CHECK(mode.m_MaxFrames == 0);
}

TEST_CASE("Sandbox smoke mode stays log-only and bounded", "[Sandbox]")
{
    char executable[] = "AntSandbox.exe";
    char smoke[] = "--smoke";
    char* argv[] = {Arg(executable), Arg(smoke)};

    const Ant::Sandbox::SandboxRunMode mode = Ant::Sandbox::ResolveSandboxRunMode(2, argv);

    CHECK_FALSE(mode.m_bEnableRenderer);
    CHECK(mode.m_MaxFrames == 3);
}

TEST_CASE("Sandbox render smoke mode renders a bounded frame count", "[Sandbox]")
{
    char executable[] = "AntSandbox.exe";
    char smokeRender[] = "--smoke-render";
    char* argv[] = {Arg(executable), Arg(smokeRender)};

    const Ant::Sandbox::SandboxRunMode mode = Ant::Sandbox::ResolveSandboxRunMode(2, argv);

    CHECK(mode.m_bEnableRenderer);
    CHECK(mode.m_MaxFrames == 3);
}
