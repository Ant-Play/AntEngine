#include "DebugUIFrame.h"
#include "DebugUIPanel.h"
#include "DebugUISystem.h"
#include "Templates/UniquePtr.h"

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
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
        void SetMaterialBinding(const Ant::RHI::MaterialBinding&) override {}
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

    class FakeShaderResourceView final : public Ant::RHI::IRHIShaderResourceView
    {
    public:
        FakeShaderResourceView(const Ant::RHI::IRHITexture& texture, std::string debugName)
            : m_Texture(texture)
            , m_DebugName(std::move(debugName))
        {
        }

        const Ant::RHI::IRHITexture& GetTexture() const noexcept override
        {
            return m_Texture;
        }

        std::string_view GetDebugName() const noexcept override
        {
            return m_DebugName;
        }

    private:
        const Ant::RHI::IRHITexture& m_Texture;
        std::string m_DebugName;
    };

    class FakeTexture final : public Ant::RHI::IRHITexture
    {
    public:
        FakeTexture()
            : m_DefaultShaderResourceView(*this, "Viewport.SRV")
        {
            m_Desc.m_Width = 1280;
            m_Desc.m_Height = 720;
            m_Desc.m_Usage = Ant::RHI::TextureUsage::ShaderResource;
            m_Desc.m_DebugName = "Viewport";
        }

        const Ant::RHI::TextureDesc& GetDesc() const noexcept override
        {
            return m_Desc;
        }

        const Ant::RHI::IRHIShaderResourceView* GetDefaultShaderResourceView() const noexcept override
        {
            return &m_DefaultShaderResourceView;
        }

    private:
        Ant::RHI::TextureDesc m_Desc;
        FakeShaderResourceView m_DefaultShaderResourceView;
    };

    class FakeDevice final : public Ant::RHI::IRHIDevice
    {
    public:
        std::string GetAdapterName() const override { return "Fake Adapter"; }
        Ant::UniquePtr<Ant::RHI::IRHISwapChain> CreateSwapChain(const Ant::RHI::SwapChainDesc&) override
        {
            return nullptr;
        }
        Ant::UniquePtr<Ant::RHI::IRHICommandList> CreateCommandList() override
        {
            return nullptr;
        }
        Ant::UniquePtr<Ant::RHI::IRHIBuffer> CreateBuffer(
            const Ant::RHI::BufferDesc&,
            const Ant::RHI::BufferInitialData*) override
        {
            return nullptr;
        }
        Ant::UniquePtr<Ant::RHI::IRHITexture> CreateTexture(
            const Ant::RHI::TextureDesc&,
            const Ant::RHI::TextureInitialData* = nullptr) override
        {
            return nullptr;
        }
        Ant::UniquePtr<Ant::RHI::IRHISampler> CreateSampler(
            const Ant::RHI::SamplerDesc&) override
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
            Ant::RHI::IRHISwapChain&,
            std::string_view debugUIIniFilename) override
        {
            ++m_InitializeCount;
            m_LastDebugUIIniFilename = std::string(debugUIIniFilename);
            if (m_bThrowDuringInitialize)
            {
                throw std::runtime_error("injected backend initialization failure");
            }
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

        bool DrawImage(
            const Ant::DebugUI::DebugUIViewportImage& image,
            float width,
            float height) override
        {
            ++m_DrawImageCount;
            m_LastViewportImage = image;
            m_LastImageWidth = width;
            m_LastImageHeight = height;
            return true;
        }

        bool m_bInitializeResult = true;
        bool m_bThrowDuringInitialize = false;
        bool m_bRawMessageHandled = true;
        std::intptr_t m_RawMessageResult = 42;
        int m_InitializeCount = 0;
        int m_BeginFrameCount = 0;
        int m_EndFrameCount = 0;
        int m_RenderCount = 0;
        int m_ShutdownCount = 0;
        int m_DrawImageCount = 0;
        std::string m_LastDebugUIIniFilename;
        float m_LastImageWidth = 0.0f;
        float m_LastImageHeight = 0.0f;
        Ant::DebugUI::DebugUIViewportImage m_LastViewportImage;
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
            m_LastImageRenderer = context.m_ImageRenderer;
            m_Draws.push_back(m_Name);
            if (m_OnDraw)
            {
                m_OnDraw();
            }
        }

        std::function<void()> m_OnDraw;
        std::uint64_t m_LastFrameIndex = 0;
        Ant::DebugUI::IDebugUIImageRenderer* m_LastImageRenderer = nullptr;

    private:
        std::string m_Name;
        std::vector<std::string>& m_Draws;
    };

    class ViewportImagePanel final : public Ant::DebugUI::IDebugUIPanel
    {
    public:
        std::string_view GetName() const noexcept override { return "ViewportImage"; }

        void Draw(const Ant::DebugUI::DebugUIFrameContext& context) override
        {
            if (context.m_ImageRenderer != nullptr)
            {
                m_bDrawImageResult = context.m_ImageRenderer->DrawImage(
                    context.m_RenderViewportImage,
                    320.0f,
                    180.0f);
            }
        }

        bool m_bDrawImageResult = false;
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
#if defined(_WIN32)
    CHECK(late.m_LastImageRenderer != nullptr);
#else
    CHECK(late.m_LastImageRenderer == nullptr);
#endif

    draws.clear();
    CHECK(system.UnregisterPanel(lateHandle));
    system.DrawPanels(context);

    CHECK(draws == std::vector<std::string>{ "early", "late-second" });
    CHECK_FALSE(system.UnregisterPanel(lateHandle));
}

TEST_CASE("Panel callbacks can unregister pending panels and register panels for the next draw", "[DebugUI][Lifetime]")
{
    Ant::DebugUI::DebugUISystem system;
    std::vector<std::string> draws;
    RecordingPanel first("first", draws);
    auto removed = std::make_unique<RecordingPanel>("removed", draws);
    RecordingPanel last("last", draws);
    RecordingPanel nextEarly("next-early", draws);
    RecordingPanel nextLate("next-late", draws);
    const auto firstHandle = system.RegisterPanel(first, 0);
    const auto removedHandle = system.RegisterPanel(*removed, 1);
    (void)system.RegisterPanel(last, 2);
    first.m_OnDraw = [&] {
        CHECK(system.UnregisterPanel(firstHandle));
        REQUIRE(system.UnregisterPanel(removedHandle));
        removed.reset();
        (void)system.RegisterPanel(nextEarly, -1);
        (void)system.RegisterPanel(nextLate, 3);
    };

    system.DrawPanels({});
    CHECK(draws == std::vector<std::string>{"first", "last"});
    draws.clear();
    system.DrawPanels({});
    CHECK(draws == std::vector<std::string>{"next-early", "last", "next-late"});
}

TEST_CASE("DebugUI frame context carries passive viewport image data", "[DebugUI][Viewport]")
{
    FakeTexture texture;
    Ant::DebugUI::DebugUIViewportRect viewport;
    Ant::DebugUI::DebugUIFrameContext context;
    context.m_RenderViewport = &viewport;
    context.m_RenderViewportImage.m_TextureView = texture.GetDefaultShaderResourceView();
    context.m_RenderViewportImage.m_Width = 1280.0f;
    context.m_RenderViewportImage.m_Height = 720.0f;

    REQUIRE(context.m_RenderViewport != nullptr);
    REQUIRE(context.m_RenderViewportImage.m_TextureView != nullptr);
    CHECK(&context.m_RenderViewportImage.m_TextureView->GetTexture() == &texture);
    CHECK(context.m_RenderViewportImage.m_Width == Catch::Approx(1280.0f));
    CHECK(context.m_RenderViewportImage.m_Height == Catch::Approx(720.0f));
}

TEST_CASE("DebugUISystem passes the backend image renderer to panels", "[DebugUI][Viewport]")
{
    auto backend = Ant::MakeUnique<RecordingBackend>();
    RecordingBackend* backendView = backend.Get();
    Ant::DebugUI::DebugUISystem system(std::move(backend));
    FakeTexture texture;
    ViewportImagePanel panel;
    [[maybe_unused]] const Ant::DebugUI::DebugUIPanelHandle panelHandle =
        system.RegisterPanel(panel);

    Ant::DebugUI::DebugUIFrameContext context;
    context.m_RenderViewportImage.m_TextureView = texture.GetDefaultShaderResourceView();
    context.m_RenderViewportImage.m_Width = 320.0f;
    context.m_RenderViewportImage.m_Height = 180.0f;

    system.DrawPanels(context);

    CHECK(panel.m_bDrawImageResult);
    CHECK(backendView->m_DrawImageCount == 1);
    CHECK(backendView->m_LastViewportImage.m_TextureView == texture.GetDefaultShaderResourceView());
    CHECK(backendView->m_LastImageWidth == Catch::Approx(320.0f));
    CHECK(backendView->m_LastImageHeight == Catch::Approx(180.0f));
}

TEST_CASE("DebugUISystem owns backend lifecycle and raw window message forwarding", "[DebugUI]")
{
    auto backend = Ant::MakeUnique<RecordingBackend>();
    RecordingBackend* backendView = backend.Get();
    Ant::DebugUI::DebugUISystem system(std::move(backend));
    FakeWindow window;
    FakeDevice device;
    FakeSwapChain swapChain;
    FakeCommandList commandList;

    REQUIRE(system.Initialize(window, device, swapChain, "TestDebugUI.ini"));
    CHECK(system.IsInitialized());
    CHECK(backendView->m_InitializeCount == 1);
    CHECK(backendView->m_LastDebugUIIniFilename == "TestDebugUI.ini");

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

TEST_CASE("DebugUI cleans failed backend initialization before a retry", "[DebugUI][Lifetime]")
{
    auto backend = Ant::MakeUnique<RecordingBackend>();
    auto* recorder = backend.Get();
    Ant::DebugUI::DebugUISystem system(std::move(backend));
    FakeWindow window;
    FakeDevice device;
    FakeSwapChain swapChain;
    SECTION("returned failure") { recorder->m_bInitializeResult = false; }
    SECTION("thrown failure") { recorder->m_bThrowDuringInitialize = true; }
    CHECK_FALSE(system.Initialize(window, device, swapChain, "Retry.ini"));
    CHECK_FALSE(system.IsInitialized());
    CHECK(recorder->m_ShutdownCount == 1);
    recorder->m_bInitializeResult = true;
    recorder->m_bThrowDuringInitialize = false;
    REQUIRE(system.Initialize(window, device, swapChain, "Retry.ini"));
    system.Shutdown();
    CHECK(recorder->m_ShutdownCount == 2);
}

TEST_CASE("DebugUISystem can end an active frame without rendering", "[DebugUI][Lifetime]")
{
    auto backend = Ant::MakeUnique<RecordingBackend>();
    RecordingBackend* backendView = backend.Get();
    Ant::DebugUI::DebugUISystem system(std::move(backend));
    FakeWindow window;
    FakeDevice device;
    FakeSwapChain swapChain;

    REQUIRE(system.Initialize(window, device, swapChain, "FrameOnlyDebugUI.ini"));

    system.BeginFrame();
    system.EndFrame();

    CHECK(backendView->m_BeginFrameCount == 1);
    CHECK(backendView->m_EndFrameCount == 1);
    CHECK(backendView->m_RenderCount == 0);
}
