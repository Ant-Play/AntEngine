#include "EngineLoop.h"
#include "Actor.h"
#include "ActorComponent.h"
#include "AssetImporter.h"
#include "AssetManager.h"
#include "AssetRegistry.h"
#include "AssetSerializer.h"
#include "Logging/Log.h"
#include "Logging/LogCommand.h"
#include "DebugUIPanel.h"
#include "DebugUISystem.h"
#include "MaterialAsset.h"
#include "Misc/Assert.h"
#include "Misc/DiagnosticsReport.h"
#include "Misc/Version.h"
#include "Math/Vector.h"
#include "Memory/Memory.h"
#include "FirstLightRenderer.h"
#include "ProjectContext.h"
#include "SceneDocument.h"
#include "SceneSerializer.h"
#include "ScriptReflection.h"
#include "StaticMeshAsset.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"
#include "TypeRegistry.h"
#include "World.h"

#include "SandboxDemoScene.h"
#include "SandboxAssetImporter.h"
#include "SandboxDynamicScene.h"
#include "SandboxNormalProof.h"
#include "SandboxRunMode.h"

#include <cstdint>
#include <atomic>
#include <chrono>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <string_view>
#include <stdexcept>
#include <utility>

#include "NullRHI.h"

#if defined(_WIN32)
#include "D3D12RHI.h"

#include <imgui.h>
#endif

ANT_DEFINE_LOG_CATEGORY_STATIC(LogSandbox, Log, VeryVerbose);

namespace
{
    std::atomic_uint64_t g_DiagnosticsReportSequence{1};

    std::string_view GetDiagnosticsReportFileStem(
        Ant::Core::DiagnosticsReportKind kind) noexcept
    {
        switch (kind)
        {
        case Ant::Core::DiagnosticsReportKind::Ensure:
            return "ensure";
        case Ant::Core::DiagnosticsReportKind::Fatal:
            return "fatal";
        }

        return "diagnostic";
    }

    std::filesystem::path MakeDiagnosticsReportPath(
        const Ant::Core::DiagnosticsReport& report)
    {
        constexpr const char* DiagnosticsReportDirectory = "Saved/Diagnostics";
        const std::uint64_t sequence =
            g_DiagnosticsReportSequence.fetch_add(1, std::memory_order_relaxed);
        const auto timestamp =
            std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::system_clock::now().time_since_epoch())
                .count();
        const std::string fileName =
            std::to_string(timestamp) +
            "-" +
            std::string(GetDiagnosticsReportFileStem(report.m_Kind)) +
            "-" +
            std::to_string(sequence) +
            ".txt";
        return std::filesystem::path(DiagnosticsReportDirectory) / fileName;
    }

    void WriteSandboxDiagnosticsReport(const Ant::Core::DiagnosticsReport& report)
    {
        const std::filesystem::path reportPath = MakeDiagnosticsReportPath(report);
        if (!Ant::Core::WriteDiagnosticsReport(report, reportPath))
        {
            std::cerr << "[Error][LogSandbox] Failed to write diagnostics report: "
                      << reportPath.string() << '\n';
        }
    }

    Ant::Reflection::TypeRegistry CreateSandboxTypeRegistry()
    {
        Ant::Reflection::TypeRegistry registry;
        Ant::Reflection::RegistrationResult registration =
            Ant::Script::RegisterRuntimeReflection(registry);
        if (registration.m_bSuccess)
        {
            registration = registry.Freeze();
        }
        if (!registration.m_bSuccess)
        {
            throw std::runtime_error(
                "failed to compose sandbox reflection registry: " + registration.m_Message);
        }
        return registry;
    }

    Ant::Asset::AssetImporter CreateSandboxAssetImporter(
        const Ant::Reflection::TypeRegistry& typeRegistry)
    {
        Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
        importer.Register(
            Ant::Asset::AssetType::Material,
            ".antmat",
            [](const Ant::Asset::AssetImportRequest& request)
            {
                std::ifstream input(request.m_Data.m_SourceFile, std::ios::binary);
                if (!input)
                {
                    return Ant::Asset::AssetImportResult{
                        .m_ErrorMessage = "failed to open material document",
                    };
                }

                const std::string text{
                    std::istreambuf_iterator<char>(input),
                    std::istreambuf_iterator<char>() };
                Ant::Serialization::MaterialAssetLoadResult loadResult =
                    Ant::Serialization::AssetSerializer::LoadMaterial(
                        text,
                        request.m_Data.m_SourceFile.string());
                if (loadResult.m_Diagnostics.HasErrors())
                {
                    return Ant::Asset::AssetImportResult{
                        .m_ErrorMessage = "failed to load material document",
                    };
                }

                Ant::Asset::LoadedAsset loaded;
                loaded.m_Data = request.m_Data;
                loaded.m_Type = Ant::Asset::AssetType::Material;
                loaded.m_Material = Ant::MakeShared<Ant::Asset::MaterialAsset>(
                    loadResult.m_Document.m_BaseColor,
                    loadResult.m_Document.m_AlbedoTexture,
                    Ant::Asset::AssetHandle{},
                    loadResult.m_Document.m_DebugName);
                return Ant::Asset::AssetImportResult{
                    .m_bSuccess = true,
                    .m_LoadedAsset = std::move(loaded),
                };
            });
        importer.Register(
            Ant::Asset::AssetType::Scene,
            ".antscene",
            [registry = &typeRegistry](const Ant::Asset::AssetImportRequest& request)
            {
                std::ifstream input(request.m_Data.m_SourceFile, std::ios::binary);
                if (!input)
                {
                    return Ant::Asset::AssetImportResult{
                        .m_ErrorMessage = "failed to open scene document",
                    };
                }

                const std::string text{
                    std::istreambuf_iterator<char>(input),
                    std::istreambuf_iterator<char>() };
                Ant::Scene::World world;
                Ant::Serialization::SceneLoadResult loadResult =
                    Ant::Serialization::SceneSerializer::LoadWorld(
                        text,
                        world,
                        *registry,
                        request.m_Data.m_SourceFile.string());
                return Ant::Sandbox::MakeSandboxSceneImportResult(
                    request.m_Data,
                    std::move(loadResult));
            });
        return importer;
    }

    class SandboxFirstLightPanel final : public Ant::DebugUI::IDebugUIPanel
    {
    public:
        std::string_view GetName() const noexcept override
        {
            return "AntEngine First Light";
        }

        void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
        {
#if defined(_WIN32)
            ImGui::SetNextWindowPos(ImVec2(16.0f, 16.0f), ImGuiCond_Always);
            ImGui::SetNextWindowBgAlpha(0.78f);

            constexpr ImGuiWindowFlags overlayFlags =
                ImGuiWindowFlags_NoDecoration |
                ImGuiWindowFlags_AlwaysAutoResize |
                ImGuiWindowFlags_NoSavedSettings |
                ImGuiWindowFlags_NoFocusOnAppearing |
                ImGuiWindowFlags_NoNav;

            if (ImGui::Begin("AntEngine First Light", nullptr, overlayFlags))
            {
                ImGui::TextUnformatted("AntEngine First Light");
                ImGui::Separator();
                ImGui::Text("Frame: %llu", static_cast<unsigned long long>(context.m_FrameIndex));
                ImGui::Text("Back buffer: %u", context.m_BackBufferIndex);
                ImGui::Text("Adapter: %.*s",
                    static_cast<int>(context.m_AdapterName.size()),
                    context.m_AdapterName.data());
            }
            ImGui::End();
#else
            (void)context;
#endif
        }
    };

    class SandboxListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        explicit SandboxListener(Ant::Sandbox::SandboxRunMode runMode)
            : m_RunMode(std::move(runMode))
            , m_TypeRegistry(CreateSandboxTypeRegistry())
            , m_AssetImporter(CreateSandboxAssetImporter(m_TypeRegistry))
            , m_AssetManager(m_AssetRegistry, m_AssetImporter)
        {
            m_World.SetTypeRegistry(&m_TypeRegistry);
        }

        Ant::Status Tick(Ant::Application::EngineLoop&, double deltaSeconds) override
        {
            if (m_Renderer)
            {
                if (m_RunMode.m_bEnableDynamicScene)
                {
                    Ant::Sandbox::TickSandboxDynamicScene(m_World, m_DynamicSceneState, deltaSeconds);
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
                const Ant::Status frameStatus = m_RenderSmokeTracker.Tick(*m_Renderer);
                if (!frameStatus)
                {
                    return frameStatus;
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

            return Ant::Status::Success();
        }

        void OnExit(Ant::Application::EngineLoop&) override
        {
            const bool bRendererWasInitialized = m_bRendererInitialized;
            if (m_Renderer)
            {
                const Ant::Status shutdownStatus = m_Renderer->Shutdown();
                if (!shutdownStatus)
                {
                    m_RenderSmokeTracker.Fail(shutdownStatus);
                }
                m_Renderer.reset();
            }
            FinalizeRenderSmoke(bRendererWasInitialized);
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

        Ant::Status OnInitRender(Ant::Application::EngineLoop& loop)
        {
            if (!m_RunMode.m_bEnableRenderer)
            {
                return Ant::Status::Success();
            }

            Ant::Application::IWindow* mainWindow = loop.GetMainWindow();
            if (mainWindow == nullptr)
            {
                ANT_LOG(LogSandbox, Error, "Cannot initialize renderer without a main window");
                return Ant::Status::Failure("Cannot initialize renderer without a main window");
            }

            m_Renderer = Ant::MakeUnique<Ant::Render::FirstLightRenderer>();
            Ant::Render::FirstLightRendererDesc rendererDesc;
            rendererDesc.m_bEnableDebugLayer = m_RunMode.m_bRequireRHIValidation;
            rendererDesc.m_bRequireRHIValidation = m_RunMode.m_bRequireRHIValidation;
            rendererDesc.m_Backend = m_RunMode.m_RHIBackend;
            rendererDesc.m_World = &m_World;
            rendererDesc.m_AssetManager = &m_AssetManager;
            rendererDesc.m_DebugUIIniFilename = "AntSandboxDebugUI.ini";
            if (m_RunMode.m_bEnableDebugUI)
            {
                rendererDesc.m_DebugUI = &m_DebugUI;
                m_FirstLightPanelHandle = m_DebugUI.RegisterPanel(m_FirstLightPanel);
            }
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
                ANT_LOG(LogSandbox, Error, "Failed to initialize first-light renderer");
                m_Renderer.reset();
                return Ant::Status::Failure("Failed to initialize first-light renderer");
            }
            m_bRendererInitialized = true;
            return Ant::Status::Success();
        }

        Ant::Status OnInit(Ant::Application::EngineLoop& loop) override
        {
            const Ant::Math::Vector3 left(1.0f, 2.0f, 3.0f);
            const Ant::Math::Vector3 right(4.0f, 5.0f, 6.0f);

            ANT_LOG(
                LogSandbox,
                Display,
                "{} {}",
                Ant::Core::GetEngineName(),
                Ant::Core::GetEngineVersion());
            ANT_LOG(LogSandbox, Display, "Vector3 dot: {}", left.Dot(right));

            if (m_RunMode.m_bSmokeNormalProof)
            {
                return Ant::Sandbox::RunNormalProof(
                    m_RunMode.m_RHIBackend,
                    m_RunMode.m_CapturePath);
            }

            const Ant::Status projectOpenStatus = OpenProject();
            if (!projectOpenStatus)
            {
                return projectOpenStatus;
            }

            if (m_RunMode.m_bEnableRenderer)
            {
                const Ant::Status buildDemoSceneStatus = BuildDemoScene();
                if (!buildDemoSceneStatus)
                {
                    return buildDemoSceneStatus;
                }
            }

            return OnInitRender(loop);
        }

    private:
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
                    LogSandbox,
                    Error,
                    "ResizeRecoveryResult program=AntSandbox success=false suspended={} applied={} presented={}",
                    suspendedFrames,
                    appliedResizes,
                    presentedFrames);
                return Ant::Status::Failure("AntSandbox resize smoke counters did not match");
            }
            ANT_LOG(
                LogSandbox,
                Display,
                "ResizeRecoveryResult program=AntSandbox success=true suspended={} applied={} presented={}",
                suspendedFrames,
                appliedResizes,
                presentedFrames);
            return Ant::Status::Success();
        }

        [[nodiscard]] bool IsRenderSmoke() const noexcept
        {
            return m_RunMode.m_bSmokeRender || m_RunMode.m_bSmokeResize;
        }

        void FinalizeRenderSmoke(bool bRendererWasInitialized)
        {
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
            const std::uint64_t expectedDraws = expectedFrames * 2;
            const std::uint64_t expectedPasses = expectedFrames;
            (void)m_RenderSmokeTracker.Validate(
                expectedFrames,
                expectedFrames,
                expectedDraws,
                expectedPasses);

            m_FinalStatus = m_RenderSmokeTracker.GetStatus();
            const Ant::Render::RenderSmokeSummary& summary =
                m_RenderSmokeTracker.GetSummary();
            if (m_FinalStatus)
            {
                ANT_LOG(
                    LogSandbox,
                    Display,
                    "SmokeResult program=AntSandbox success=true frames={} presented={} draws={} passes={}",
                    summary.m_Frames,
                    summary.m_Presented,
                    summary.m_Draws,
                    summary.m_Passes);
            }
            else
            {
                ANT_LOG(
                    LogSandbox,
                    Error,
                    "SmokeResult program=AntSandbox success=false frames={} presented={} draws={} passes={}",
                    summary.m_Frames,
                    summary.m_Presented,
                    summary.m_Draws,
                    summary.m_Passes);
            }
        }

        Ant::Status OpenProject()
        {
            Ant::Project::ProjectContextOpenResult projectResult =
                Ant::Project::ProjectContext::Open(m_RunMode.m_ProjectFile);
            if (!projectResult.IsValid())
            {
                ANT_LOG(
                    LogSandbox,
                    Error,
                    "Failed to open project {}: {}",
                    m_RunMode.m_ProjectFile,
                    projectResult.GetErrorMessage());
                return Ant::Status::Failure("Failed to open project: " +
                    projectResult.GetErrorMessage());
            }

            m_ProjectContext = std::move(projectResult.m_Context);
            m_AssetImporter = CreateSandboxAssetImporter(m_TypeRegistry);
            const Ant::Asset::AssetRegistryScanResult scanResult =
                m_AssetRegistry.ScanContentRoots(m_ProjectContext);
            if (!scanResult.m_bPublished)
            {
                const std::string diagnosticMessage = scanResult.m_Diagnostics.empty()
                    ? "unknown fatal scan error"
                    : scanResult.m_Diagnostics.front().m_Message;
                return Ant::Status::Failure(
                    "asset registry initialization failed: " + diagnosticMessage);
            }

            m_AssetManager.Reset(m_AssetRegistry, m_AssetImporter);
            ANT_LOG(LogSandbox, Display, "Project opened: {}", m_ProjectContext.GetProjectName());
            ANT_LOG(
                LogSandbox,
                Display,
                "Asset registry scan completed: entries={} diagnostics={}",
                m_AssetRegistry.EnumerateAssets().size(),
                m_AssetRegistry.GetDiagnostics().size());
            return Ant::Status::Success();
        }

        Ant::Status BuildDemoScene()
        {
            m_DemoMeshAsset = Ant::Sandbox::BuildSandboxDemoSceneFromProjectAssets(
                m_World,
                m_DynamicSceneState,
                m_AssetManager);
            if (m_DemoMeshAsset == nullptr)
            {
                ANT_LOG(LogSandbox, Error, "Failed to build demo scene from project asset references");
                return Ant::Status::Failure(
                    "Failed to build demo scene from project asset references");
            }

            ANT_LOG(LogSandbox, Display, "Sandbox demo scene built from project asset references");
            return Ant::Status::Success();
        }

        Ant::Sandbox::SandboxRunMode m_RunMode;
        Ant::Reflection::TypeRegistry m_TypeRegistry;
        Ant::Scene::World m_World;
        Ant::Sandbox::SandboxDynamicSceneState m_DynamicSceneState;
        Ant::Project::ProjectContext m_ProjectContext;
        Ant::Asset::AssetRegistry m_AssetRegistry;
        Ant::Asset::AssetImporter m_AssetImporter;
        Ant::Asset::AssetManager m_AssetManager;
        Ant::SharedPtr<Ant::Asset::StaticMeshAsset> m_DemoMeshAsset;
        Ant::DebugUI::DebugUISystem m_DebugUI;
        SandboxFirstLightPanel m_FirstLightPanel;
        Ant::DebugUI::DebugUIPanelHandle m_FirstLightPanelHandle = 0;
        Ant::UniquePtr<Ant::Render::FirstLightRenderer> m_Renderer;
        Ant::Render::RenderSmokeTracker m_RenderSmokeTracker;
        Ant::Status m_FinalStatus = Ant::Status::Success();
        bool m_bRendererInitialized = false;
        bool m_bSmokeResultEmitted = false;
        std::uint32_t m_ResizeSmokeFrame = 0;
    };
}

int main(int argc, char** argv)
{
    try
    {
#if defined(_WIN32)
        Ant::D3D12::RegisterD3D12Backend();
#endif
        Ant::NullRHI::RegisterNullBackend();
        Ant::Core::Debug::SetDiagnosticsReportHandler(WriteSandboxDiagnosticsReport);

        const Ant::Sandbox::SandboxRunMode runMode = Ant::Sandbox::ResolveSandboxRunMode(argc, argv);
        if (!runMode.m_ErrorMessage.empty())
        {
            ANT_LOG(LogSandbox, Error, "Invalid run mode: {}", runMode.m_ErrorMessage);
            return 1;
        }
        if (!runMode.m_LogCommands.empty())
        {
            const Ant::Result<Ant::Core::LogCommandOutput, std::string> logCommandResult =
                Ant::Core::ApplyLogCommandList(runMode.m_LogCommands);
            if (!logCommandResult)
            {
                ANT_LOG(LogSandbox, Error, "Invalid --log-cmds: {}", logCommandResult.GetError());
                return 1;
            }
        }

        int result = 0;
        {
            SandboxListener listener(runMode);

            Ant::Application::EngineLoopDesc desc;
            desc.m_MainWindowDesc.m_Title = "AntEngine Sandbox";
            desc.m_MainWindowDesc.m_Width = 1280;
            desc.m_MainWindowDesc.m_Height = 720;
            desc.m_Listener = &listener;
            desc.m_MaxFrames = runMode.m_MaxFrames;

            Ant::Application::EngineLoop engineLoop;
            result = engineLoop.Run(desc);
            if (result == 0 && !listener.GetFinalStatus())
            {
                result = static_cast<int>(
                    Ant::Application::EngineExitCode::ListenerTickFailed);
            }
        }

        Ant::Memory::DumpMemorySummaryToLog("Shutdown memory summary");
        Ant::Core::Logger::Get().Flush();
        return result;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "[Error][LogSandbox] Unhandled exception: " << exception.what() << '\n';
        return 1;
    }
}
