#include "DebugUIFrame.h"
#include "DebugUIPanel.h"
#include "DebugUISystem.h"

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    class FakeWindow final : public Ant::Application::IWindow
    {
    public:
        void Show() override {}
        void Destroy() override {}
        bool IsValid() const noexcept override { return true; }
        void* GetNativeHandle() const noexcept override { return reinterpret_cast<void*>(0x1234); }
        std::uint32_t GetWidth() const noexcept override { return 1280; }
        std::uint32_t GetHeight() const noexcept override { return 720; }
    };

    class FakeSwapChain final : public Ant::RHI::IRHISwapChain
    {
    public:
        std::uint32_t GetCurrentBackBufferIndex() const override { return 1; }
        void Resize(std::uint32_t, std::uint32_t) override {}
        void Present(bool) override {}
    };

    class FakeCommandList final : public Ant::RHI::IRHICommandList
    {
    public:
        void Begin() override {}
        void Transition(const Ant::RHI::ResourceTransitionDesc&) override {}
        void BeginSwapChainRenderPass(
            Ant::RHI::IRHISwapChain&,
            const Ant::RHI::SwapChainRenderPassDesc&) override {}
        void EndSwapChainRenderPass(Ant::RHI::IRHISwapChain&) override {}
        void BeginTextureRenderPass(const Ant::RHI::TextureRenderPassDesc&) override {}
        void EndTextureRenderPass() override {}
        void SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants&) override {}
        void SetMeshUniformData(const Ant::RHI::MeshUniformData&) override {}
        void DrawMesh(const Ant::RHI::DrawMeshDesc&) override {}
        void End() override {}
    };

    class FakeCommandQueue final : public Ant::RHI::IRHICommandQueue
    {
    public:
        std::uint64_t Execute(Ant::RHI::IRHICommandList&) override { return 0; }
        std::uint64_t GetCompletedFenceValue() const override { return 0; }
        void WaitForIdle() override {}
    };

    class FakeDevice final : public Ant::RHI::IRHIDevice
    {
    public:
        std::string GetAdapterName() const override { return "Fake Adapter"; }
        std::unique_ptr<Ant::RHI::IRHISwapChain> CreateSwapChain(const Ant::RHI::SwapChainDesc&) override
        {
            return nullptr;
        }
        std::unique_ptr<Ant::RHI::IRHICommandList> CreateCommandList() override
        {
            return nullptr;
        }
        std::unique_ptr<Ant::RHI::IRHIBuffer> CreateBuffer(
            const Ant::RHI::BufferDesc&,
            const Ant::RHI::BufferInitialData*) override
        {
            return nullptr;
        }
        std::unique_ptr<Ant::RHI::IRHITexture> CreateTexture(
            const Ant::RHI::TextureDesc&) override
        {
            return nullptr;
        }
        Ant::RHI::IRHICommandQueue& GetGraphicsQueue() override { return m_Queue; }

    private:
        FakeCommandQueue m_Queue;
    };

    class RecordingBackend final : public Ant::DebugUI::IDebugUIBackend
    {
    public:
        bool Initialize(
            Ant::Application::IWindow&,
            Ant::RHI::IRHIDevice&,
            Ant::RHI::IRHISwapChain&) override
        {
            ++m_InitializeCount;
            return m_bInitializeResult;
        }

        void BeginFrame() override { ++m_BeginFrameCount; }
        void EndFrame() override { ++m_EndFrameCount; }
        void Render(Ant::RHI::IRHICommandList&) override { ++m_RenderCount; }

        bool ProcessRawWindowMessage(
            void* nativeWindowHandle,
            std::uint32_t message,
            std::uintptr_t wParam,
            std::intptr_t lParam,
            std::intptr_t& outResult) override
        {
            m_LastNativeWindowHandle = nativeWindowHandle;
            m_LastMessage = message;
            m_LastWParam = wParam;
            m_LastLParam = lParam;
            outResult = m_RawMessageResult;
            return m_bRawMessageHandled;
        }

        void Shutdown() override { ++m_ShutdownCount; }

        bool m_bInitializeResult = true;
        bool m_bRawMessageHandled = true;
        std::intptr_t m_RawMessageResult = 42;
        int m_InitializeCount = 0;
        int m_BeginFrameCount = 0;
        int m_EndFrameCount = 0;
        int m_RenderCount = 0;
        int m_ShutdownCount = 0;
        void* m_LastNativeWindowHandle = nullptr;
        std::uint32_t m_LastMessage = 0;
        std::uintptr_t m_LastWParam = 0;
        std::intptr_t m_LastLParam = 0;
    };

    class RecordingPanel final : public Ant::DebugUI::IDebugUIPanel
    {
    public:
        RecordingPanel(std::string name, std::vector<std::string>& draws)
            : m_Name(std::move(name))
            , m_Draws(draws)
        {
        }

        std::string_view GetName() const noexcept override { return m_Name; }

        void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
        {
            m_LastFrameIndex = context.m_FrameIndex;
            m_Draws.push_back(m_Name);
        }

        std::uint64_t m_LastFrameIndex = 0;

    private:
        std::string m_Name;
        std::vector<std::string>& m_Draws;
    };
}

TEST_CASE("DebugUISystem draws registered panels by priority then registration order", "[DebugUI]")
{
    Ant::DebugUI::DebugUISystem system;
    std::vector<std::string> draws;
    RecordingPanel late("late", draws);
    RecordingPanel early("early", draws);
    RecordingPanel lateSecond("late-second", draws);

    const Ant::DebugUI::DebugUIPanelHandle lateHandle = system.RegisterPanel(late, 100);
    [[maybe_unused]] const Ant::DebugUI::DebugUIPanelHandle earlyHandle = system.RegisterPanel(early, 10);
    [[maybe_unused]] const Ant::DebugUI::DebugUIPanelHandle lateSecondHandle = system.RegisterPanel(lateSecond, 100);

    Ant::DebugUI::DebugUIFrameContext context;
    context.m_FrameIndex = 7;
    system.DrawPanels(context);

    CHECK(draws == std::vector<std::string>{ "early", "late", "late-second" });
    CHECK(late.m_LastFrameIndex == 7);

    draws.clear();
    CHECK(system.UnregisterPanel(lateHandle));
    system.DrawPanels(context);

    CHECK(draws == std::vector<std::string>{ "early", "late-second" });
    CHECK_FALSE(system.UnregisterPanel(lateHandle));
}

TEST_CASE("DebugUI frame context carries passive viewport image data", "[DebugUI][Viewport]")
{
    Ant::DebugUI::DebugUIViewportRect viewport;
    Ant::DebugUI::DebugUIFrameContext context;
    context.m_RenderViewport = &viewport;
    context.m_RenderViewportImage.m_TextureId = 0x12345678u;
    context.m_RenderViewportImage.m_Width = 1280.0f;
    context.m_RenderViewportImage.m_Height = 720.0f;

    REQUIRE(context.m_RenderViewport != nullptr);
    CHECK(context.m_RenderViewportImage.m_TextureId == 0x12345678u);
    CHECK(context.m_RenderViewportImage.m_Width == Catch::Approx(1280.0f));
    CHECK(context.m_RenderViewportImage.m_Height == Catch::Approx(720.0f));
}

TEST_CASE("DebugUISystem owns backend lifecycle and raw window message forwarding", "[DebugUI]")
{
    auto backend = std::make_unique<RecordingBackend>();
    RecordingBackend* backendView = backend.get();
    Ant::DebugUI::DebugUISystem system(std::move(backend));
    FakeWindow window;
    FakeDevice device;
    FakeSwapChain swapChain;
    FakeCommandList commandList;

    REQUIRE(system.Initialize(window, device, swapChain));
    CHECK(system.IsInitialized());
    CHECK(backendView->m_InitializeCount == 1);

    system.BeginFrame();
    system.Render(commandList);

    CHECK(backendView->m_BeginFrameCount == 1);
    CHECK(backendView->m_RenderCount == 1);

    std::intptr_t result = 0;
    CHECK(system.HandleRawWindowMessage(reinterpret_cast<void*>(0x4567), 0x0200, 11, 22, result));
    CHECK(result == 42);
    CHECK(backendView->m_LastNativeWindowHandle == reinterpret_cast<void*>(0x4567));
    CHECK(backendView->m_LastMessage == 0x0200);
    CHECK(backendView->m_LastWParam == 11);
    CHECK(backendView->m_LastLParam == 22);

    system.Shutdown();

    CHECK_FALSE(system.IsInitialized());
    CHECK(backendView->m_ShutdownCount == 1);
}

TEST_CASE("DebugUISystem can end an active frame without rendering", "[DebugUI][Lifetime]")
{
    auto backend = std::make_unique<RecordingBackend>();
    RecordingBackend* backendView = backend.get();
    Ant::DebugUI::DebugUISystem system(std::move(backend));
    FakeWindow window;
    FakeDevice device;
    FakeSwapChain swapChain;

    REQUIRE(system.Initialize(window, device, swapChain));

    system.BeginFrame();
    system.EndFrame();

    CHECK(backendView->m_BeginFrameCount == 1);
    CHECK(backendView->m_EndFrameCount == 1);
    CHECK(backendView->m_RenderCount == 0);
}
