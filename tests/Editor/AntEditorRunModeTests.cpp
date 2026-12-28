#include "AntEditorRunMode.h"
#include "EditorProjectBrowser.h"
#include "EditorContext.h"
#include "EditorSceneDocument.h"
#include "EditorSceneDialogs.h"

#include <catch_amalgamated.hpp>

#include <fstream>
#include <filesystem>
#include <initializer_list>
#include <stdexcept>
#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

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
    CHECK_FALSE(mode.m_SceneCommands.has_value());
    CHECK(mode.m_ProjectFile.empty());
    CHECK(mode.m_bShowProjectBrowser);
    CHECK_FALSE(mode.m_bRenderHidden);
}

TEST_CASE("AntEditor keeps the project browser out of commands and hidden runs bounded", "[Editor][RunMode]")
{
    CHECK_FALSE(Resolve({"AntEditor","--scene-commands=edit.json"}).m_bShowProjectBrowser);
    CHECK_FALSE(Resolve({"AntEditor","--smoke-render"}).m_bShowProjectBrowser);
    CHECK_FALSE(Resolve({"AntEditor","--render-hidden"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor","--window-capture=editor.ppm"}).m_ErrorMessage.empty());
    const auto background=Resolve({"AntEditor","--render-hidden","--max-frames","8","--rhi=d3d12",
        "--window-capture=editor.ppm","--smoke-open-project=Hello.antproject"});
    CHECK(background.m_bRenderHidden);
    CHECK(background.m_bShowProjectBrowser);
    CHECK(background.m_ErrorMessage.empty());
    CHECK(background.m_StartupSmokeProject.value()=="Hello.antproject");
    CHECK(background.m_WindowCapture.value()=="editor.ppm");
    CHECK_FALSE(Resolve({"AntEditor","--project=Mine.antproject","--smoke-open-project=Other.antproject",
        "--render-hidden","--max-frames","8"}).m_ErrorMessage.empty());
}

TEST_CASE("The project browser creates and reopens an independent project", "[Editor][Projects]")
{
    using Browser = Ant::Editor::EditorProjectBrowser;
    namespace fs = std::filesystem;
    const auto parent = fs::temp_directory_path() / ("AntStart-" + Ant::Guid::NewGuid().ToString());
    struct Cleanup
    {
        fs::path m_Path;
        ~Cleanup() { std::error_code ec; fs::remove_all(m_Path,ec); }
    } cleanup{parent};
    REQUIRE_FALSE(fs::exists(parent));
    CHECK(Browser::NewProjectFile(parent,"../outside").empty());
    CHECK(Browser::NewProjectFile(parent,"bad/name").empty());
    CHECK(Browser::NewProjectFile(parent,"..").empty());
    CHECK(Browser::NewProjectFile(parent,"").empty());
    const auto path = Browser::NewProjectFile(parent, "My First Project");
    CHECK(path == parent/"My First Project"/"My First Project.antproject");
    Ant::Editor::EditorContext first;
    REQUIRE_FALSE(first.GetDocument().IsOpen());
    CHECK_FALSE(Browser::Activate(first,{path,false}));
    CHECK_FALSE(fs::exists(path));
    const auto created = Browser::Activate(first,{path,true});
    INFO(created.GetError());
    REQUIRE(created);
    CHECK(first.GetWorld().GetActorCount() == 1);
    CHECK(first.GetDocument().GetPath().filename() == "Startup.antscene");
    const auto scene = first.GetDocument().GetSceneId();
    Ant::Editor::EditorContext second;
    CHECK_FALSE(Browser::Activate(second,{path,true}));
    REQUIRE(Browser::Activate(second,{path,false}));
    CHECK(second.GetDocument().GetSceneId() == scene);
    CHECK_FALSE(second.GetDocument().IsDirty());
}

TEST_CASE("AntEditor smoke mode is bounded and renderer-free", "[Editor][RunMode]")
{
    const Ant::Editor::AntEditorRunMode mode = Resolve({ "AntEditor", "--smoke" });

    CHECK_FALSE(mode.m_bEnableRenderer);
    CHECK_FALSE(mode.m_bShowProjectBrowser);
    CHECK(mode.m_ProjectFile.find("Sample.antproject") != std::string::npos);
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
    CHECK(listener.find(".m_Surface = expectedFrames * 2") != std::string::npos);
    CHECK(listener.find(".m_Shadow = 0") != std::string::npos);
    CHECK(listener.find(".m_Composite = bTonemapSupported ? expectedFrames : 0") != std::string::npos);

    const std::size_t resizeSmokeTest = cmake.find("NAME AntEditorD3D12ResizeSmoke");
    REQUIRE(resizeSmokeTest != std::string::npos);
    const std::string resizeSmokeContract = cmake.substr(resizeSmokeTest, 1200);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_MAX_FRAMES=6") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_FRAMES=4") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_PRESENTED=4") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_DRAWS=12") != std::string::npos);
    CHECK(resizeSmokeContract.find("-DANT_SMOKE_EXPECTED_PASSES=12") != std::string::npos);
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

    CHECK_FALSE(equalsMode.m_bShowProjectBrowser);
    CHECK_FALSE(separatedMode.m_bShowProjectBrowser);
    CHECK(equalsMode.m_ProjectFile == "Custom.antproject");
    CHECK(separatedMode.m_ProjectFile == "Other.antproject");
}

TEST_CASE("AntEditor scene command mode accepts an explicit batch without rendering", "[Editor][RunMode][Commands]")
{
    const auto mode = Resolve({"AntEditor", "--scene-commands", "plans/scene edits.json", "--project", "Work.antproject"});
    REQUIRE(mode.m_SceneCommands.has_value());
    CHECK(*mode.m_SceneCommands == "plans/scene edits.json");
    CHECK(mode.m_ProjectFile == "Work.antproject");
    CHECK(mode.m_ErrorMessage.empty());
    CHECK_FALSE(mode.m_bEnableRenderer);
    CHECK_FALSE(mode.m_bEnableDebugUI);
    CHECK(Resolve({"AntEditor", "--scene-commands=commands.json"}).m_SceneCommands.value() == "commands.json");
    CHECK_FALSE(Resolve({"AntEditor", "--scene-commands", "--project=p"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor", "--scene-commands=a", "--scene-commands=b"}).m_ErrorMessage.empty());
    CHECK_FALSE(Resolve({"AntEditor", "--scene-commands=a", "--smoke-render"}).m_ErrorMessage.empty());
}

TEST_CASE("Scene prompts preserve dirty edits and resolve the pending close exactly once", "[Editor][RunMode][Document][Close]")
{
    namespace fs = std::filesystem;
    using Dialogs = Ant::Editor::EditorSceneDialogs;
    struct Project
    {
        fs::path m_Root = fs::current_path() / ("EditorPrompt-" + Ant::Guid::NewGuid().ToString());
        ~Project()
        {
            std::error_code error;
            fs::remove_all(m_Root, error);
        }
    } project;
    fs::create_directories(project.m_Root / "Content");
    const fs::path descriptor = project.m_Root / "Prompt.antproject";
    std::ofstream(descriptor) << R"({"FileVersion":1,"Name":"Prompt","ContentRoots":[{"Name":"Game","Path":"Content"}]})";
    Ant::Editor::EditorContext context;
    REQUIRE(context.OpenProject(descriptor).IsValid());
    auto& doc = context.GetDocument();
    REQUIRE(doc.OpenStartup().HasValue());
    REQUIRE(doc.CreateActor("Keep me").HasValue());
    Dialogs dialogs(context);

    dialogs.Request(Dialogs::Intent::New);
    REQUIRE(dialogs.GetPrompt() == Dialogs::Prompt::Changes);
    dialogs.Cancel();
    CHECK(context.GetWorld().GetActorCount() == 1);
    CHECK(doc.IsDirty());

    dialogs.Request(Dialogs::Intent::Close);
    dialogs.Cancel();
    CHECK(dialogs.TakeCloseDecision() == std::optional<bool>{false});
    CHECK_FALSE(dialogs.TakeCloseDecision().has_value());

    dialogs.Request(Dialogs::Intent::Close);
    dialogs.Save();
    REQUIRE(dialogs.GetPrompt() == Dialogs::Prompt::SavePath);
    dialogs.SaveAs(project.m_Root / "OutsideContent.antscene");
    CHECK(dialogs.GetPrompt() == Dialogs::Prompt::Error);
    CHECK_FALSE(dialogs.GetError().empty());
    CHECK(dialogs.TakeCloseDecision() == std::optional<bool>{false});
    CHECK(doc.IsDirty());
    dialogs.Cancel();

    const auto path = project.m_Root / "Content" / "Saved.antscene";
    dialogs.Request(Dialogs::Intent::Close);
    dialogs.Save();
    dialogs.SaveAs(path);
    CHECK(dialogs.TakeCloseDecision() == std::optional<bool>{true});
    CHECK_FALSE(dialogs.TakeCloseDecision().has_value());
    REQUIRE(fs::is_regular_file(path));
    CHECK_FALSE(doc.IsDirty());

    REQUIRE(doc.CreateActor("Second actor").HasValue());
    REQUIRE(doc.WriteRecovery().HasValue());
    REQUIRE(doc.HasRecoverySnapshot());
    dialogs.Request(Dialogs::Intent::Close);
    dialogs.Discard();
    CHECK(dialogs.TakeCloseDecision() == std::optional<bool>{true});
    CHECK_FALSE(doc.HasRecoverySnapshot());

    dialogs.Request(Dialogs::Intent::New);
    dialogs.Save();
    REQUIRE(dialogs.GetPrompt() == Dialogs::Prompt::None);
    CHECK(context.GetWorld().GetActorCount() == 0);
    CHECK_FALSE(doc.IsDirty());
    dialogs.Open(path);
    CHECK(context.GetWorld().GetActorCount() == 2);
}

TEST_CASE("AntEditor rejects a project flag without a value", "[Editor][RunMode][Project]")
{
    const Ant::Editor::AntEditorRunMode terminalMode =
        Resolve({ "AntEditor", "--project" });
    const Ant::Editor::AntEditorRunMode optionMode =
        Resolve({ "AntEditor", "--project", "--smoke" });

    CHECK_FALSE(terminalMode.m_bShowProjectBrowser);
    CHECK_FALSE(optionMode.m_bShowProjectBrowser);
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

#if defined(_WIN32)
TEST_CASE("AntEditor executable embeds per-monitor DPI and UTF-8 settings", "[Editor][Windows][DPI]")
{
    struct ResourceImage
    {
        HMODULE module = ::LoadLibraryExW(std::filesystem::path(ANT_EDITOR_EXECUTABLE).c_str(),
            nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
        ~ResourceImage() { if (module) ::FreeLibrary(module); }
    } image;
    REQUIRE(image.module != nullptr);
    const HRSRC resource = ::FindResourceW(image.module, MAKEINTRESOURCEW(1), MAKEINTRESOURCEW(24));
    REQUIRE(resource != nullptr);
    const HGLOBAL loaded = ::LoadResource(image.module, resource);
    REQUIRE(loaded != nullptr);
    const auto* data = static_cast<const char*>(::LockResource(loaded));
    REQUIRE(data != nullptr);
    const std::string_view manifest(data, ::SizeofResource(image.module, resource));
    CHECK(manifest.find("dpiAwareness") != std::string_view::npos);
    CHECK(manifest.find("PerMonitorV2") != std::string::npos);
    CHECK(manifest.find("activeCodePage") != std::string_view::npos);
    CHECK(manifest.find(">UTF-8</") != std::string_view::npos);
}
#endif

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
