#include <Ant/Application/Application.h>
#include <Ant/Application/EngineLoop.h>

#include <catch_amalgamated.hpp>

namespace
{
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

        std::shared_ptr<Ant::Application::IWindow> MakeWindow(
            const Ant::Application::WindowDesc& desc) override
        {
            m_LastDesc = desc;
            m_Window = std::make_shared<TestWindow>();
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
        std::shared_ptr<TestWindow> m_Window;
        int m_PumpCount = 0;
        bool m_bShouldQuit = false;
    };

    class CountingListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        void OnInit(Ant::Application::EngineLoop&) override
        {
            ++m_InitCount;
        }

        void Tick(Ant::Application::EngineLoop&, double) override
        {
            ++m_TickCount;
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

        int m_InitCount = 0;
        int m_TickCount = 0;
        int m_ExitCount = 0;
        void* m_LastNativeWindowHandle = nullptr;
        std::uint32_t m_LastMessage = 0;
        std::uintptr_t m_LastWParam = 0;
        std::intptr_t m_LastLParam = 0;
        Ant::Application::NativeWindowMessageResult m_RawMessageResult;
    };
}

TEST_CASE("EngineLoop initializes application and ticks a bounded run", "[Application][EngineLoop]")
{
    auto application = std::make_unique<TestApplication>();
    TestApplication* rawApplication = application.get();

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

TEST_CASE("EngineLoop requests exit on window close", "[Application][EngineLoop]")
{
    auto application = std::make_unique<TestApplication>();
    TestApplication* rawApplication = application.get();

    Ant::Application::EngineLoop loop(std::move(application));
    Ant::Application::EngineLoopDesc desc;
    desc.m_MaxFrames = 100;

    REQUIRE(loop.Init(desc));
    REQUIRE(rawApplication->m_Window != nullptr);

    loop.OnWindowClose(*rawApplication->m_Window);

    CHECK(loop.IsExitRequested());
    loop.Exit();
}

TEST_CASE("EngineLoop exposes main window after initialization", "[Application][EngineLoop]")
{
    auto application = std::make_unique<TestApplication>();
    TestApplication* rawApplication = application.get();

    Ant::Application::EngineLoop loop(std::move(application));
    Ant::Application::EngineLoopDesc desc;

    REQUIRE(loop.Init(desc));
    REQUIRE(rawApplication->m_Window != nullptr);

    CHECK(loop.GetMainWindow() == rawApplication->m_Window.get());

    loop.Exit();
    CHECK(loop.GetMainWindow() == nullptr);
}

TEST_CASE("EngineLoop forwards raw native window messages to listener", "[Application][EngineLoop]")
{
    auto application = std::make_unique<TestApplication>();
    TestApplication* rawApplication = application.get();

    Ant::Application::EngineLoop loop(std::move(application));
    CountingListener listener;
    listener.m_RawMessageResult = Ant::Application::NativeWindowMessageResult::Handled(42);

    Ant::Application::EngineLoopDesc desc;
    desc.m_Listener = &listener;

    REQUIRE(loop.Init(desc));
    REQUIRE(rawApplication->m_Window != nullptr);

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
