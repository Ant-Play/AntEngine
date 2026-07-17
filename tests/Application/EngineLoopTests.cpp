#include "Application.h"
#include "EngineLoop.h"
#include "FirstLightRenderer.h"
#include "Misc/Result.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"

#include <catch_amalgamated.hpp>

#include <fstream>
#include <array>
#include <stdexcept>
#include <string>

namespace
{
    std::string ReadWindowsApplicationSource()
    {
        std::ifstream input(
            std::string(ANT_APPLICATION_WINDOWS_PRIVATE_DIR) + "/WindowsApplication.cpp");
        if (!input)
        {
            throw std::runtime_error("Failed to open WindowsApplication.cpp");
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ReadWindowHeader()
    {
        std::ifstream input(
            std::string(ANT_APPLICATION_WINDOWS_PRIVATE_DIR) + "/../../Public/Window.h");
        if (!input)
        {
            throw std::runtime_error("Failed to open Window.h");
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ReadWindowsWindowHeader()
    {
        std::ifstream input(
            std::string(ANT_APPLICATION_WINDOWS_PRIVATE_DIR) + "/WindowsWindow.h");
        if (!input)
        {
            throw std::runtime_error("Failed to open WindowsWindow.h");
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ReadWindowsWindowSource()
    {
        std::ifstream input(
            std::string(ANT_APPLICATION_WINDOWS_PRIVATE_DIR) + "/WindowsWindow.cpp");
        if (!input)
        {
            throw std::runtime_error("Failed to open WindowsWindow.cpp");
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ExtractSourceRange(
        const std::string& source,
        const std::string& beginMarker,
        const std::string& endMarker)
    {
        const std::size_t begin = source.find(beginMarker);
        if (begin == std::string::npos)
        {
            throw std::runtime_error("Begin marker not found: " + beginMarker);
        }

        const std::size_t end = source.find(endMarker, begin + beginMarker.size());
        if (end == std::string::npos)
        {
            throw std::runtime_error("End marker not found: " + endMarker);
        }

        return source.substr(begin, end - begin);
    }

    class TestWindow final : public Ant::Application::IWindow
    {
    public:
        void Show() override {}
        void Destroy() override { m_bValid = false; }
        bool IsValid() const noexcept override { return m_bValid; }
        void* GetNativeHandle() const noexcept override { return nullptr; }
        std::uint32_t GetWidth() const noexcept override { return 64; }
        std::uint32_t GetHeight() const noexcept override { return 32; }

        bool m_bValid = true;
    };

    class TestApplication final : public Ant::Application::IApplication
    {
    public:
        void SetMessageHandler(Ant::Application::IApplicationMessageHandler* messageHandler) override
        {
            m_MessageHandler = messageHandler;
        }

        Ant::SharedPtr<Ant::Application::IWindow> MakeWindow(
            const Ant::Application::WindowDesc& desc) override
        {
            m_LastDesc = desc;
            m_Window = Ant::MakeShared<TestWindow>();
            return m_Window;
        }

        void PumpMessages(float timeDeltaSeconds) override
        {
            (void)timeDeltaSeconds;
            ++m_PumpCount;
        }

        bool ShouldQuit() const noexcept override { return m_bShouldQuit; }
        void RequestQuit() noexcept override { m_bShouldQuit = true; }

        Ant::Application::IApplicationMessageHandler* m_MessageHandler = nullptr;
        Ant::Application::WindowDesc m_LastDesc;
        Ant::SharedPtr<TestWindow> m_Window;
        int m_PumpCount = 0;
        bool m_bShouldQuit = false;
    };

    class CountingListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        Ant::Status OnInit(Ant::Application::EngineLoop&) override
        {
            ++m_InitCount;
            return Ant::Status::Success();
        }

        Ant::Status Tick(Ant::Application::EngineLoop&, double) override
        {
            ++m_TickCount;
            return Ant::Status::Success();
        }

        void OnExit(Ant::Application::EngineLoop&) override
        {
            ++m_ExitCount;
        }

        Ant::Application::NativeWindowMessageResult OnRawWindowMessage(
            Ant::Application::EngineLoop&,
            Ant::Application::IWindow&,
            void* nativeWindowHandle,
            std::uint32_t message,
            std::uintptr_t wParam,
            std::intptr_t lParam) override
        {
            m_LastNativeWindowHandle = nativeWindowHandle;
            m_LastMessage = message;
            m_LastWParam = wParam;
            m_LastLParam = lParam;
            return m_RawMessageResult;
        }

        void OnWindowResize(
            Ant::Application::EngineLoop&,
            Ant::Application::IWindow&,
            std::uint32_t width,
            std::uint32_t height) override
        {
            m_LastResizeWidth = width;
            m_LastResizeHeight = height;
            ++m_ResizeCount;
        }

        int m_InitCount = 0;
        int m_TickCount = 0;
        int m_ExitCount = 0;
        int m_ResizeCount = 0;
        std::uint32_t m_LastResizeWidth = 0;
        std::uint32_t m_LastResizeHeight = 0;
        void* m_LastNativeWindowHandle = nullptr;
        std::uint32_t m_LastMessage = 0;
        std::uintptr_t m_LastWParam = 0;
        std::intptr_t m_LastLParam = 0;
        Ant::Application::NativeWindowMessageResult m_RawMessageResult;
    };

    class StatusListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        Ant::Status m_Init = Ant::Status::Success();
        Ant::Status m_Tick = Ant::Status::Success();
        int m_ExitCount = 0;

        Ant::Status OnInit(Ant::Application::EngineLoop&) override { return m_Init; }
        Ant::Status Tick(Ant::Application::EngineLoop&, double) override { return m_Tick; }
        void OnExit(Ant::Application::EngineLoop&) override { ++m_ExitCount; }
    };

    class ReentrantExitListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        void OnExit(Ant::Application::EngineLoop& loop) override
        {
            ++m_ExitCount;
            if (m_ExitCount == 1)
            {
                loop.Exit();
            }
        }

        int m_ExitCount = 0;
    };

    class TickExitListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        Ant::Status Tick(Ant::Application::EngineLoop& loop, double) override
        {
            ++m_TickCount;
            loop.Exit();
            return Ant::Status::Success();
        }

        void OnExit(Ant::Application::EngineLoop&) override
        {
            ++m_ExitCount;
        }

        int m_TickCount = 0;
        int m_ExitCount = 0;
    };

    class FailingFrameSource final : public Ant::Render::IRenderFrameSource
    {
    public:
        explicit FailingFrameSource(std::string failure)
            : m_Failure(std::move(failure))
        {
        }

        Ant::Render::RenderFrameResult RenderFrame() override
        {
            ++m_CallCount;
            return Ant::Render::RenderFrameResult{
                .m_Status = Ant::Status::Failure(m_Failure),
            };
        }

        int m_CallCount = 0;

    private:
        std::string m_Failure;
    };

    class RenderFrameListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        explicit RenderFrameListener(Ant::Render::IRenderFrameSource& renderer)
            : m_Renderer(renderer)
        {
        }

        Ant::Status Tick(Ant::Application::EngineLoop&, double) override
        {
            return m_Tracker.Tick(m_Renderer);
        }

        void OnExit(Ant::Application::EngineLoop&) override
        {
            ++m_ExitCount;
        }

        Ant::Render::RenderSmokeTracker m_Tracker;
        int m_ExitCount = 0;

    private:
        Ant::Render::IRenderFrameSource& m_Renderer;
    };
}

TEST_CASE("EngineLoop initializes application and ticks a bounded run", "[Application][EngineLoop]")
{
    auto application = Ant::MakeUnique<TestApplication>();
    TestApplication* rawApplication = application.Get();

    Ant::Application::EngineLoop loop(std::move(application));

    CountingListener listener;
    Ant::Application::EngineLoopDesc desc;
    desc.m_MainWindowDesc.m_Title = "Test Window";
    desc.m_MaxFrames = 3;
    desc.m_Listener = &listener;

    const int result = loop.Run(desc);

    CHECK(result == 0);
    CHECK(rawApplication->m_MessageHandler == &loop);
    CHECK(rawApplication->m_LastDesc.m_Title == "Test Window");
    CHECK(rawApplication->m_PumpCount == 3);
    CHECK(listener.m_InitCount == 1);
    CHECK(listener.m_TickCount == 3);
    CHECK(listener.m_ExitCount == 1);
}

TEST_CASE("EngineLoop returns the listener initialization failure code", "[Application][EngineLoop][Status]")
{
    Ant::Application::EngineLoop loop(Ant::MakeUnique<TestApplication>());
    StatusListener listener;
    listener.m_Init = Ant::Status::Failure("listener initialization failed");

    Ant::Application::EngineLoopDesc desc;
    desc.m_Listener = &listener;

    const int result = loop.Run(desc);

    CHECK(result == static_cast<int>(
        Ant::Application::EngineExitCode::ListenerInitializationFailed));
    CHECK(listener.m_ExitCount == 1);
}

TEST_CASE("EngineLoop Init reports listener failure and cleans up partial initialization", "[Application][EngineLoop][Status][Lifecycle]")
{
    Ant::Application::EngineLoop loop(Ant::MakeUnique<TestApplication>());
    StatusListener listener;
    listener.m_Init = Ant::Status::Failure("listener initialization failed");

    Ant::Application::EngineLoopDesc desc;
    desc.m_Listener = &listener;

    CHECK_FALSE(loop.Init(desc));
    CHECK(loop.IsExitRequested());
    CHECK(loop.GetMainWindow() == nullptr);
    CHECK(listener.m_ExitCount == 1);

    loop.Exit();
    CHECK(listener.m_ExitCount == 1);
}

TEST_CASE("EngineLoop ignores Exit reentry from OnExit", "[Application][EngineLoop][Status][Lifecycle]")
{
    Ant::Application::EngineLoop loop(Ant::MakeUnique<TestApplication>());
    ReentrantExitListener listener;

    Ant::Application::EngineLoopDesc desc;
    desc.m_Listener = &listener;
    desc.m_MaxFrames = 1;

    CHECK(loop.Run(desc) == static_cast<int>(Ant::Application::EngineExitCode::Success));
    CHECK(listener.m_ExitCount == 1);
    CHECK(loop.GetMainWindow() == nullptr);
}

TEST_CASE("EngineLoop direct Exit from Tick requests loop termination", "[Application][EngineLoop][Status][Lifecycle]")
{
    auto application = Ant::MakeUnique<TestApplication>();
    TestApplication* rawApplication = application.Get();
    Ant::Application::EngineLoop loop(std::move(application));
    TickExitListener listener;

    Ant::Application::EngineLoopDesc desc;
    desc.m_Listener = &listener;
    REQUIRE(loop.Init(desc));

    loop.Tick();

    CHECK(loop.IsExitRequested());
    CHECK(rawApplication->ShouldQuit());
    CHECK(loop.GetMainWindow() == nullptr);
    CHECK(listener.m_TickCount == 1);
    CHECK(listener.m_ExitCount == 1);
}

TEST_CASE("EngineLoop returns the listener tick failure code", "[Application][EngineLoop][Status]")
{
    Ant::Application::EngineLoop loop(Ant::MakeUnique<TestApplication>());
    StatusListener listener;
    listener.m_Tick = Ant::Status::Failure("listener tick failed");

    Ant::Application::EngineLoopDesc desc;
    desc.m_Listener = &listener;

    const int result = loop.Run(desc);

    CHECK(result == static_cast<int>(Ant::Application::EngineExitCode::ListenerTickFailed));
    CHECK(listener.m_ExitCount == 1);
}

TEST_CASE("EngineLoop returns a non-zero program code for every renderer frame-stage failure", "[Application][EngineLoop][Status][Renderer]")
{
    constexpr std::array FailureNames{
        "SyncWorld failed",
        "viewport allocation failed",
        "graph execution failed",
        "submit failed",
    };

    for (const char* failureName : FailureNames)
    {
        DYNAMIC_SECTION(failureName)
        {
            Ant::Application::EngineLoop loop(Ant::MakeUnique<TestApplication>());
            FailingFrameSource renderer(failureName);
            RenderFrameListener listener(renderer);

            Ant::Application::EngineLoopDesc desc;
            desc.m_Listener = &listener;
            desc.m_MaxFrames = 3;

            const int result = loop.Run(desc);

            CHECK(result == static_cast<int>(
                Ant::Application::EngineExitCode::ListenerTickFailed));
            CHECK(renderer.m_CallCount == 1);
            CHECK(listener.m_ExitCount == 1);
            CHECK_FALSE(listener.m_Tracker.GetStatus());
            CHECK(listener.m_Tracker.GetStatus().GetError() == failureName);
        }
    }
}

TEST_CASE("EngineLoop requests exit on window close", "[Application][EngineLoop]")
{
    auto application = Ant::MakeUnique<TestApplication>();
    TestApplication* rawApplication = application.Get();

    Ant::Application::EngineLoop loop(std::move(application));
    Ant::Application::EngineLoopDesc desc;
    desc.m_MaxFrames = 100;

    REQUIRE(loop.Init(desc));
    REQUIRE(rawApplication->m_Window);

    loop.OnWindowClose(*rawApplication->m_Window);

    CHECK(loop.IsExitRequested());
    loop.Exit();
}

TEST_CASE("EngineLoop exposes main window after initialization", "[Application][EngineLoop]")
{
    auto application = Ant::MakeUnique<TestApplication>();
    TestApplication* rawApplication = application.Get();

    Ant::Application::EngineLoop loop(std::move(application));
    Ant::Application::EngineLoopDesc desc;

    REQUIRE(loop.Init(desc));
    REQUIRE(rawApplication->m_Window);

    CHECK(loop.GetMainWindow() == rawApplication->m_Window.Get());

    loop.Exit();
    CHECK(loop.GetMainWindow() == nullptr);
}

TEST_CASE("EngineLoop forwards raw native window messages to listener", "[Application][EngineLoop]")
{
    auto application = Ant::MakeUnique<TestApplication>();
    TestApplication* rawApplication = application.Get();

    Ant::Application::EngineLoop loop(std::move(application));
    CountingListener listener;
    listener.m_RawMessageResult = Ant::Application::NativeWindowMessageResult::Handled(42);

    Ant::Application::EngineLoopDesc desc;
    desc.m_Listener = &listener;

    REQUIRE(loop.Init(desc));
    REQUIRE(rawApplication->m_Window);

    void* nativeWindowHandle = reinterpret_cast<void*>(0x1234);
    const Ant::Application::NativeWindowMessageResult result = loop.OnRawWindowMessage(
        *rawApplication->m_Window,
        nativeWindowHandle,
        0x0201u,
        7u,
        -9);

    CHECK(result.m_bHandled);
    CHECK(result.m_Result == 42);
    CHECK(listener.m_LastNativeWindowHandle == nativeWindowHandle);
    CHECK(listener.m_LastMessage == 0x0201u);
    CHECK(listener.m_LastWParam == 7u);
    CHECK(listener.m_LastLParam == -9);

    loop.Exit();
}

TEST_CASE("EngineLoop forwards window resize messages to listener", "[Application][EngineLoop][Resize]")
{
    auto application = Ant::MakeUnique<TestApplication>();
    TestApplication* rawApplication = application.Get();

    Ant::Application::EngineLoop loop(std::move(application));
    CountingListener listener;

    Ant::Application::EngineLoopDesc desc;
    desc.m_Listener = &listener;

    REQUIRE(loop.Init(desc));
    REQUIRE(rawApplication->m_Window);

    loop.OnWindowResize(*rawApplication->m_Window, 1920, 1080);

    CHECK(listener.m_ResizeCount == 1);
    CHECK(listener.m_LastResizeWidth == 1920);
    CHECK(listener.m_LastResizeHeight == 1080);

    loop.Exit();
}

TEST_CASE("WindowsApplication keeps renderer size synchronized during interactive resize", "[Application][Windows][Resize]")
{
    const std::string source = ReadWindowsApplicationSource();

    CHECK(source.find("case WM_ENTERSIZEMOVE:") != std::string::npos);
    CHECK(source.find("m_bInSizeMove = true") != std::string::npos);
    CHECK(source.find("TrackWindowResizeDuringSizeMove(width, height)") != std::string::npos);
    CHECK(source.find("case WM_EXITSIZEMOVE:") != std::string::npos);
    CHECK(source.find("SynchronizeWindowClientSize(*window)") != std::string::npos);
    CHECK(source.find("GetClientRect(") != std::string::npos);
    CHECK(source.find("window.UpdateSize(width, height)") != std::string::npos);
    CHECK(source.find("m_MessageHandler->OnWindowResize(window, width, height)") !=
        std::string::npos);

    const std::string sizeMoveBody = ExtractSourceRange(
        source,
        "        case WM_ENTERSIZEMOVE:",
        "        case WM_KEYDOWN:");
    CHECK(sizeMoveBody.find("        case WM_SIZE:") != std::string::npos);
    CHECK(sizeMoveBody.find("if (m_bInSizeMove)") != std::string::npos);
    CHECK(sizeMoveBody.find("TrackWindowResizeDuringSizeMove(width, height)") !=
        std::string::npos);
    CHECK(sizeMoveBody.find("NotifyWindowResize(*window, width, height)") != std::string::npos);
    CHECK(sizeMoveBody.find("TrackWindowResizeDuringSizeMove(width, height)") <
        sizeMoveBody.find("NotifyWindowResize(*window, width, height)"));
}

TEST_CASE("WindowsApplication enables DPI awareness before creating windows", "[Application][Windows][DPI]")
{
    const std::string source = ReadWindowsApplicationSource();

    CHECK(source.find("EnableProcessDpiAwareness();") != std::string::npos);
    CHECK(source.find("SetProcessDpiAwarenessContext") != std::string::npos);
    CHECK(source.find("DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2") != std::string::npos);

    const std::string constructorBody = ExtractSourceRange(
        source,
        "WindowsApplication::WindowsApplication()",
        "WindowsApplication::~WindowsApplication()");
    const std::size_t dpiAwareness = constructorBody.find("EnableProcessDpiAwareness();");
    const std::size_t registerWindowClass = constructorBody.find("RegisterWindowClass()");

    REQUIRE(dpiAwareness != std::string::npos);
    REQUIRE(registerWindowClass != std::string::npos);
    CHECK(dpiAwareness < registerWindowClass);
}

TEST_CASE("Windows windows expose a client-area render surface for swap chains", "[Application][Windows][Resize]")
{
    const std::string windowHeader = ReadWindowHeader();
    const std::string windowsWindowHeader = ReadWindowsWindowHeader();
    const std::string windowsWindowSource = ReadWindowsWindowSource();

    CHECK(windowHeader.find("GetRenderNativeHandle()") != std::string::npos);
    CHECK(windowHeader.find("return GetNativeHandle();") != std::string::npos);

    CHECK(windowsWindowHeader.find("GetRenderNativeHandle() const noexcept override") !=
        std::string::npos);
    CHECK(windowsWindowHeader.find("m_RenderWindowHandle") != std::string::npos);
    CHECK(windowsWindowHeader.find("ResizeRenderSurface") != std::string::npos);

    CHECK(windowsWindowSource.find("CreateRenderSurface") != std::string::npos);
    CHECK(windowsWindowSource.find("WS_CHILD") != std::string::npos);
    CHECK(windowsWindowSource.find("WS_DISABLED") != std::string::npos);
    CHECK(windowsWindowSource.find("GetClientRect(m_WindowHandle") != std::string::npos);
    CHECK(windowsWindowSource.find("MoveWindow(m_RenderWindowHandle") != std::string::npos);
    CHECK(windowsWindowSource.find("DestroyWindow(renderWindowHandle)") != std::string::npos);
}

TEST_CASE("WindowsApplication can trace resize geometry during interactive resize", "[Application][Windows][Resize][Trace]")
{
    const std::string source = ReadWindowsApplicationSource();

    CHECK(source.find("ANT_DEBUGUI_TRACE") != std::string::npos);
    CHECK(source.find("TraceWindowGeometry(") != std::string::npos);
    CHECK(source.find("WindowMessageName(message)") != std::string::npos);
    CHECK(source.find("WM_WINDOWPOSCHANGED") != std::string::npos);
    CHECK(source.find("ClientRect=(") != std::string::npos);
    CHECK(source.find("WindowRect=(") != std::string::npos);
    CHECK(source.find("ClientOrigin=(") != std::string::npos);
    CHECK(source.find("ExtendedFrameBounds=(") != std::string::npos);
    CHECK(source.find("TryGetDwmExtendedFrameBounds") != std::string::npos);
    CHECK(source.find("m_SizeMoveTraceFrames") != std::string::npos);
    CHECK(source.find("\"notify-resize-size-move\"") != std::string::npos);
    CHECK(source.find("\"notify-resize\"") != std::string::npos);
    CHECK(source.find("\"exit-size-move-sync\"") != std::string::npos);
    CHECK(source.find("OutputDebugStringA") != std::string::npos);
}
