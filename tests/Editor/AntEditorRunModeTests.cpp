#include "AntEditorRunMode.h"

#include <catch_amalgamated.hpp>

#include <fstream>
#include <initializer_list>
#include <stdexcept>
#include <string>

namespace
{
    Ant::Editor::AntEditorRunMode Resolve(std::initializer_list<const char*> args)
    {
        return Ant::Editor::ResolveAntEditorRunMode(
            static_cast<int>(args.size()),
            const_cast<char**>(args.begin()));
    }

    std::string ReadAntEditorProgramFile(const char* fileName)
    {
        std::ifstream input(std::string(ANT_EDITOR_PROGRAM_DIR) + "/" + fileName);
        if (!input)
        {
            throw std::runtime_error(std::string("Failed to open ") + fileName);
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }
}

TEST_CASE("AntEditor default mode is interactive and renderer-enabled", "[Editor][RunMode]")
{
    const Ant::Editor::AntEditorRunMode mode = Resolve({ "AntEditor" });

    CHECK(mode.m_bEnableRenderer);
    CHECK(mode.m_bEnableDebugUI);
    CHECK(mode.m_RHIBackend == Ant::RHI::RHIBackendType::Default);
    CHECK(mode.m_MaxFrames == 0);
    CHECK(mode.m_ProjectFile.find("Sample.antproject") != std::string::npos);
}

TEST_CASE("AntEditor smoke mode is bounded and renderer-free", "[Editor][RunMode]")
{
    const Ant::Editor::AntEditorRunMode mode = Resolve({ "AntEditor", "--smoke" });

    CHECK_FALSE(mode.m_bEnableRenderer);
    CHECK(mode.m_bEnableDebugUI);
    CHECK(mode.m_RHIBackend == Ant::RHI::RHIBackendType::Default);
    CHECK(mode.m_MaxFrames == 3);
}

TEST_CASE("AntEditor render smoke mode is bounded and renderer-enabled", "[Editor][RunMode]")
{
    const Ant::Editor::AntEditorRunMode mode = Resolve({ "AntEditor", "--smoke-render" });

    CHECK(mode.m_bEnableRenderer);
    CHECK(mode.m_bEnableDebugUI);
    CHECK(mode.m_RHIBackend == Ant::RHI::RHIBackendType::Default);
    CHECK(mode.m_MaxFrames == 3);
}

TEST_CASE("AntEditor validates smoke-only renderer failure stages", "[Editor][RunMode][Failure]")
{
    const Ant::Editor::AntEditorRunMode validMode = Resolve({
        "AntEditor",
        "--smoke-render",
        "--smoke-fail-stage=submit",
    });
    REQUIRE(validMode.m_SmokeFailureStage.has_value());
    CHECK(*validMode.m_SmokeFailureStage == Ant::Render::FirstLightFrameStage::Submit);
    CHECK(validMode.m_ErrorMessage.empty());

    const Ant::Editor::AntEditorRunMode nonSmokeMode = Resolve({
        "AntEditor",
        "--smoke-fail-stage=sync-world",
    });
    CHECK_FALSE(nonSmokeMode.m_ErrorMessage.empty());

    const Ant::Editor::AntEditorRunMode missingMode = Resolve({
        "AntEditor",
        "--smoke-render",
        "--smoke-fail-stage",
    });
    CHECK_FALSE(missingMode.m_ErrorMessage.empty());

    const Ant::Editor::AntEditorRunMode emptyMode = Resolve({
        "AntEditor",
        "--smoke-render",
        "--smoke-fail-stage=",
    });
    CHECK_FALSE(emptyMode.m_ErrorMessage.empty());

    const Ant::Editor::AntEditorRunMode unknownMode = Resolve({
        "AntEditor",
        "--smoke-render",
        "--smoke-fail-stage=unknown",
    });
    CHECK_FALSE(unknownMode.m_ErrorMessage.empty());
}

TEST_CASE("AntEditor resize smoke suspends and restores across bounded frames", "[Editor][RunMode][Resize]")
{
    const Ant::Editor::AntEditorRunMode mode = Resolve({ "AntEditor", "--smoke-resize" });
    const std::string listener = ReadAntEditorProgramFile("src/AntEditorListener.h");
    const std::string cmake = ReadAntEditorProgramFile("CMakeLists.txt");

    CHECK(mode.m_bEnableRenderer);
    CHECK(mode.m_bSmokeResize);
    CHECK(mode.m_MaxFrames == 6);

    const std::size_t firstResize = listener.find("Resize(960, 540)");
    const std::size_t suspendedResize = listener.find("Resize(0, 0)");
    const std::size_t restoredResize = listener.find("Resize(1280, 720)");
    REQUIRE(firstResize != std::string::npos);
    REQUIRE(suspendedResize != std::string::npos);
    REQUIRE(restoredResize != std::string::npos);
    CHECK(firstResize < suspendedResize);
    CHECK(suspendedResize < restoredResize);
    CHECK(listener.find("m_ResizeSmokeFrame == 6") != std::string::npos);
    CHECK(listener.find("suspendedFrames == 2") != std::string::npos);
    CHECK(listener.find("appliedResizes == 2") != std::string::npos);
    CHECK(listener.find("presentedFrames == 4") != std::string::npos);
    CHECK(listener.find("ResizeRecoveryResult program=AntEditor") != std::string::npos);

    const std::size_t resizeSmokeTest = cmake.find("NAME AntEditorD3D12ResizeSmoke");
    REQUIRE(resizeSmokeTest != std::string::npos);
    const std::string resizeSmokeContract = cmake.substr(resizeSmokeTest, 1200);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_MAX_FRAMES=6") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_FRAMES=4") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_PRESENTED=4") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_DRAWS=8") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_SUSPENDED=2") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_APPLIED=2") != std::string::npos);
}

TEST_CASE("AntEditor render mode can select D3D12 explicitly", "[Editor][RunMode][RHI]")
{
    const Ant::Editor::AntEditorRunMode mode =
        Resolve({ "AntEditor", "--smoke-render", "--rhi=d3d12" });

    CHECK(mode.m_bEnableRenderer);
    CHECK(mode.m_bEnableDebugUI);
    CHECK(mode.m_RHIBackend == Ant::RHI::RHIBackendType::D3D12);
    CHECK(mode.m_MaxFrames == 3);
}

TEST_CASE("AntEditor render mode can select NullRHI without DebugUI", "[Editor][RunMode][RHI]")
{
    const Ant::Editor::AntEditorRunMode mode =
        Resolve({ "AntEditor", "--smoke-render", "--rhi=null" });

    CHECK(mode.m_bEnableRenderer);
    CHECK_FALSE(mode.m_bEnableDebugUI);
    CHECK(mode.m_RHIBackend == Ant::RHI::RHIBackendType::Null);
    CHECK(mode.m_MaxFrames == 3);
}

TEST_CASE("AntEditor max frames argument overrides smoke defaults", "[Editor][RunMode]")
{
    const Ant::Editor::AntEditorRunMode smokeMode = Resolve(
        { "AntEditor", "--smoke", "--max-frames", "5" });
    const Ant::Editor::AntEditorRunMode renderMode = Resolve(
        { "AntEditor", "--smoke-render", "--max-frames", "7" });

    CHECK_FALSE(smokeMode.m_bEnableRenderer);
    CHECK(smokeMode.m_MaxFrames == 5);
    CHECK(renderMode.m_bEnableRenderer);
    CHECK(renderMode.m_MaxFrames == 7);
}

TEST_CASE("AntEditor captures startup log command arguments", "[Editor][RunMode][Log]")
{
    const Ant::Editor::AntEditorRunMode separatedMode =
        Resolve({ "AntEditor", "--log-cmds", "LogCore Verbose" });
    const Ant::Editor::AntEditorRunMode equalsMode =
        Resolve({ "AntEditor", "--log-cmds=LogAntEditor VeryVerbose" });

    CHECK(separatedMode.m_LogCommands == "LogCore Verbose");
    CHECK(equalsMode.m_LogCommands == "LogAntEditor VeryVerbose");
}

TEST_CASE("AntEditor captures explicit project path arguments", "[Editor][RunMode][Project]")
{
    const Ant::Editor::AntEditorRunMode equalsMode =
        Resolve({ "AntEditor", "--project=Custom.antproject" });
    const Ant::Editor::AntEditorRunMode separatedMode =
        Resolve({ "AntEditor", "--project", "Other.antproject" });

    CHECK(equalsMode.m_ProjectFile == "Custom.antproject");
    CHECK(separatedMode.m_ProjectFile == "Other.antproject");
}

TEST_CASE("AntEditor rejects a project flag without a value", "[Editor][RunMode][Project]")
{
    const Ant::Editor::AntEditorRunMode terminalMode =
        Resolve({ "AntEditor", "--project" });
    const Ant::Editor::AntEditorRunMode optionMode =
        Resolve({ "AntEditor", "--project", "--smoke" });

    CHECK(terminalMode.m_ProjectFile.empty());
    CHECK(optionMode.m_ProjectFile.empty());
}

TEST_CASE("AntEditor installs diagnostics report writer during startup", "[Editor][RunMode][Diagnostics]")
{
    const std::string main = ReadAntEditorProgramFile("src/Main.cpp");
    const std::string listener = ReadAntEditorProgramFile("src/AntEditorListener.h");

    CHECK(main.find("SetDiagnosticsReportHandler") != std::string::npos);
    CHECK(main.find("WriteDiagnosticsReport") != std::string::npos);
    CHECK(main.find("Saved/Diagnostics") != std::string::npos);
    CHECK(listener.find("GetDiagnosticsModel()") != std::string::npos);
    CHECK(listener.find("AddReport(report)") != std::string::npos);
    CHECK(listener.find("GetDiagnosticsReportHandler") != std::string::npos);
}

TEST_CASE("AntEditor normal startup does not emit a deliberate error demo", "[Editor][RunMode][Log]")
{
    const std::string listener = ReadAntEditorProgramFile("src/AntEditorListener.h");

    CHECK(listener.find("EmitLogColorDemo") == std::string::npos);
    CHECK(listener.find("Log color demo") == std::string::npos);
    CHECK(listener.find("ANT_LOG(LogAntEditor, Error, \"Log color demo") == std::string::npos);
}

TEST_CASE("AntEditor required validation mode is explicit and render bounded", "[Editor][RunMode][RHI][Validation]")
{
    const Ant::Editor::AntEditorRunMode mode = Resolve({
        "AntEditor",
        "--smoke-render",
        "--rhi=d3d12",
        "--rhi-validation=required",
    });

    CHECK(mode.m_bSmokeRender);
    CHECK(mode.m_bRequireRHIValidation);
    CHECK(mode.m_RHIBackend == Ant::RHI::RHIBackendType::D3D12);
    CHECK(mode.m_MaxFrames == 3);
}

TEST_CASE("AntEditor embeds a PerMonitorV2 DPI awareness manifest", "[Editor][Windows][DPI]")
{
    const std::string cmake = ReadAntEditorProgramFile("CMakeLists.txt");
    const std::string manifest = ReadAntEditorProgramFile("AntEditor.manifest");

    CHECK(cmake.find("MANIFESTINPUT") != std::string::npos);
    CHECK(cmake.find("AntEditor.manifest") != std::string::npos);
    CHECK(manifest.find("dpiAwareness") != std::string::npos);
    CHECK(manifest.find("PerMonitorV2") != std::string::npos);
}

TEST_CASE("AntEditor registers NullRHI and exposes a NullRHI smoke", "[Editor][RHI]")
{
    const std::string cmake = ReadAntEditorProgramFile("CMakeLists.txt");
    const std::string main = ReadAntEditorProgramFile("src/Main.cpp");

    CHECK(cmake.find("Ant::NullRHI") != std::string::npos);
    CHECK(cmake.find("AntEditorNullRHISmoke") != std::string::npos);
    CHECK(cmake.find("ANT_SMOKE_RHI=null") != std::string::npos);
    CHECK(cmake.find("VerifyRenderSmoke.cmake") != std::string::npos);
    CHECK(main.find("#include \"NullRHI.h\"") != std::string::npos);
    CHECK(main.find("Ant::NullRHI::RegisterNullBackend()") != std::string::npos);
}

TEST_CASE("AntEditor demo scene uses project asset handles with a textured foreground", "[Editor][Material]")
{
    const std::string demoScene = ReadAntEditorProgramFile("src/AntEditorDemoScene.h");

    CHECK(demoScene.find("#include \"AssetManager.h\"") != std::string::npos);
    CHECK(demoScene.find("#include \"AssetPath.h\"") != std::string::npos);
    CHECK(demoScene.find("#include \"DirectionalLightComponent.h\"") != std::string::npos);
    CHECK(demoScene.find("asset://Game/Materials/Checker.antmat") != std::string::npos);
    CHECK(demoScene.find("EditorKeyLight") != std::string::npos);
    CHECK(demoScene.find("SetLoadedStaticMeshHandle") != std::string::npos);
    CHECK(demoScene.find("SetLoadedMaterialHandle") != std::string::npos);
    CHECK(demoScene.find("SetMaterialBaseColor") != std::string::npos);
}
