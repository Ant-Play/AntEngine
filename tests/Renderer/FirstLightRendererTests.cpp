#include "FirstLightRenderer.h"

#include "NullRHI.h"
#include "RHISwapChain.h"

#include <catch_amalgamated.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

namespace
{
    class RecordingSwapChain final : public Ant::RHI::IRHISwapChain
    {
    public:
        std::uint32_t GetCurrentBackBufferIndex() const override
        {
            return 0;
        }

        void Resize(std::uint32_t width, std::uint32_t height) override
        {
            m_ResizeCalls.emplace_back(width, height);
        }

        void Present(bool) override
        {
            ++m_PresentCount;
        }

        std::vector<std::pair<std::uint32_t, std::uint32_t>> m_ResizeCalls;
        std::uint32_t m_PresentCount = 0;
    };

    class RendererTestWindow final : public Ant::Application::IWindow
    {
    public:
        RendererTestWindow(std::uint32_t width, std::uint32_t height)
            : m_Width(width)
            , m_Height(height)
        {
        }

        void Show() override {}
        void Destroy() override { m_bValid = false; }
        bool IsValid() const noexcept override { return m_bValid; }
        void* GetNativeHandle() const noexcept override
        {
            return reinterpret_cast<void*>(static_cast<std::uintptr_t>(1));
        }
        void* GetRenderNativeHandle() const noexcept override
        {
            return reinterpret_cast<void*>(static_cast<std::uintptr_t>(2));
        }
        std::uint32_t GetWidth() const noexcept override { return m_Width; }
        std::uint32_t GetHeight() const noexcept override { return m_Height; }

    private:
        std::uint32_t m_Width = 0;
        std::uint32_t m_Height = 0;
        bool m_bValid = true;
    };

    Ant::Render::FirstLightRendererDesc MakeNullRendererDesc()
    {
        Ant::NullRHI::RegisterNullBackend();
        Ant::Render::FirstLightRendererDesc desc;
        desc.m_Backend = Ant::RHI::RHIBackendType::Null;
        desc.m_bEnableDebugLayer = false;
        return desc;
    }

    class FakeFrameSource final : public Ant::Render::IRenderFrameSource
    {
    public:
        explicit FakeFrameSource(std::vector<Ant::Render::RenderFrameResult> results)
            : m_Results(std::move(results))
        {
        }

        Ant::Render::RenderFrameResult RenderFrame() override
        {
            ++m_CallCount;
            REQUIRE(m_NextResult < m_Results.size());
            return m_Results[m_NextResult++];
        }

        std::size_t m_CallCount = 0;

    private:
        std::vector<Ant::Render::RenderFrameResult> m_Results;
        std::size_t m_NextResult = 0;
    };
}

TEST_CASE("FirstLight render surface suspends zero extent and resizes once on restore", "[Renderer][Resize]")
{
    Ant::Render::FirstLightRenderSurfaceState surface;
    RecordingSwapChain swapChain;
    std::uint32_t executedFrames = 0;

    surface.RequestResize(0, 0);
    CHECK(surface.IsSuspended());
    for (std::uint32_t frame = 0; frame < 3; ++frame)
    {
        if (surface.PrepareFrame(swapChain))
        {
            ++executedFrames;
            swapChain.Present(false);
        }
    }

    CHECK(executedFrames == 0);
    CHECK(swapChain.m_ResizeCalls.empty());
    CHECK(swapChain.m_PresentCount == 0);
    CHECK(surface.GetSuspendedFrameCount() == 3);
    CHECK(surface.GetAppliedResizeCount() == 0);

    surface.RequestResize(1280, 720);
    CHECK_FALSE(surface.IsSuspended());
    REQUIRE(surface.PrepareFrame(swapChain));
    ++executedFrames;
    swapChain.Present(false);

    REQUIRE(swapChain.m_ResizeCalls.size() == 1);
    CHECK(swapChain.m_ResizeCalls[0] == std::pair<std::uint32_t, std::uint32_t>(1280, 720));
    CHECK(swapChain.m_PresentCount == 1);
    CHECK(surface.GetAppliedResizeCount() == 1);

    REQUIRE(surface.PrepareFrame(swapChain));
    ++executedFrames;
    swapChain.Present(false);
    CHECK(executedFrames == 2);
    CHECK(swapChain.m_ResizeCalls.size() == 1);
    CHECK(swapChain.m_PresentCount == 2);
    CHECK(surface.GetAppliedResizeCount() == 1);
}

TEST_CASE("FirstLightRenderer returns authoritative counters for a completed frame", "[Renderer][FrameResult]")
{
    RendererTestWindow window(64, 32);
    Ant::Render::FirstLightRenderer renderer;
    REQUIRE(renderer.Init(window, MakeNullRendererDesc()));

    const Ant::Render::RenderFrameResult result = renderer.RenderFrame();

    REQUIRE(result.m_Status);
    CHECK(result.m_FrameNumber == 1);
    CHECK(result.m_SubmittedDraws == 1);
    CHECK(result.m_ExecutedPasses == 1);
    CHECK(result.m_bPresented);
    CHECK(renderer.GetCompletedFrameCount() == 1);
    CHECK(renderer.Shutdown());
}

TEST_CASE("FirstLightRenderer reports zero extent as a successful non-presented frame", "[Renderer][FrameResult][Resize]")
{
    RendererTestWindow window(0, 0);
    Ant::Render::FirstLightRenderer renderer;
    REQUIRE(renderer.Init(window, MakeNullRendererDesc()));

    const Ant::Render::RenderFrameResult result = renderer.RenderFrame();

    REQUIRE(result.m_Status);
    CHECK(result.m_FrameNumber == 0);
    CHECK(result.m_SubmittedDraws == 0);
    CHECK(result.m_ExecutedPasses == 0);
    CHECK_FALSE(result.m_bPresented);
    CHECK(renderer.GetCompletedFrameCount() == 0);
    CHECK(renderer.GetSuspendedFrameCount() == 1);
    CHECK(renderer.Shutdown());
}

TEST_CASE("FirstLightRenderer relinquishes client callbacks on shutdown", "[Renderer][Lifetime]")
{
    RendererTestWindow window(64, 32);
    Ant::Render::FirstLightRenderer renderer;
    std::weak_ptr<int> captured;
    {
        auto lifetime = std::make_shared<int>(0);
        captured = lifetime;
        auto desc = MakeNullRendererDesc();
        desc.m_FrameStageHook = [lifetime](Ant::Render::FirstLightFrameStage) {
            ++*lifetime;
            return Ant::Status::Success();
        };
        REQUIRE(renderer.Init(window, desc));
    }
    REQUIRE_FALSE(captured.expired());
    REQUIRE(renderer.Shutdown());
    CHECK(captured.expired());
    CHECK(renderer.Shutdown());
}

TEST_CASE("FirstLight frame stages use stable command-line tokens", "[Renderer][FrameResult][Failure][RunMode]")
{
    using Ant::Render::FirstLightFrameStage;

    CHECK(Ant::Render::ParseFirstLightFrameStage("sync-world") ==
        FirstLightFrameStage::SyncWorld);
    CHECK(Ant::Render::ParseFirstLightFrameStage("viewport-allocation") ==
        FirstLightFrameStage::ViewportAllocation);
    CHECK(Ant::Render::ParseFirstLightFrameStage("graph-execution") ==
        FirstLightFrameStage::GraphExecution);
    CHECK(Ant::Render::ParseFirstLightFrameStage("submit") ==
        FirstLightFrameStage::Submit);
    CHECK_FALSE(Ant::Render::ParseFirstLightFrameStage("unknown").has_value());

    CHECK(Ant::Render::GetFirstLightFrameStageToken(FirstLightFrameStage::SyncWorld) ==
        "sync-world");
    CHECK(Ant::Render::GetFirstLightFrameStageToken(FirstLightFrameStage::ViewportAllocation) ==
        "viewport-allocation");
    CHECK(Ant::Render::GetFirstLightFrameStageToken(FirstLightFrameStage::GraphExecution) ==
        "graph-execution");
    CHECK(Ant::Render::GetFirstLightFrameStageToken(FirstLightFrameStage::Submit) ==
        "submit");
}

TEST_CASE("FirstLightRenderer propagates every injected frame-stage failure", "[Renderer][FrameResult][Failure]")
{
    struct FailureCase
    {
        Ant::Render::FirstLightFrameStage m_Stage;
        std::string_view m_Name;
    };
    constexpr std::array FailureCases{
        FailureCase{Ant::Render::FirstLightFrameStage::SyncWorld, "SyncWorld"},
        FailureCase{Ant::Render::FirstLightFrameStage::ViewportAllocation, "viewport allocation"},
        FailureCase{Ant::Render::FirstLightFrameStage::GraphExecution, "graph execution"},
        FailureCase{Ant::Render::FirstLightFrameStage::Submit, "submit"},
    };

    for (const FailureCase& failureCase : FailureCases)
    {
        DYNAMIC_SECTION(failureCase.m_Name)
        {
            RendererTestWindow window(64, 32);
            Ant::Render::FirstLightRenderer renderer;
            Ant::Render::FirstLightRendererDesc desc = MakeNullRendererDesc();
            desc.m_FrameStageHook =
                [failingStage = failureCase.m_Stage](Ant::Render::FirstLightFrameStage stage)
                {
                    return stage == failingStage
                        ? Ant::Status::Failure("injected frame-stage failure")
                        : Ant::Status::Success();
                };
            REQUIRE(renderer.Init(window, desc));

            const Ant::Render::RenderFrameResult result = renderer.RenderFrame();

            CHECK_FALSE(result.m_Status);
            CHECK(result.m_Status.GetError().find(failureCase.m_Name) != std::string::npos);
            CHECK_FALSE(result.m_bPresented);
            CHECK(renderer.GetCompletedFrameCount() == 0);
            CHECK(renderer.Shutdown());
        }
    }
}

TEST_CASE("RenderSmokeTracker forwards fake renderer failures and counts completed frames", "[Renderer][FrameResult][Smoke]")
{
    FakeFrameSource successfulRenderer({
        Ant::Render::RenderFrameResult{
            .m_FrameNumber = 1,
            .m_SubmittedDraws = 2,
            .m_ExecutedPasses = 2,
            .m_bPresented = true,
        },
        Ant::Render::RenderFrameResult{
            .m_FrameNumber = 2,
            .m_SubmittedDraws = 2,
            .m_ExecutedPasses = 2,
            .m_bPresented = true,
        },
    });
    Ant::Render::RenderSmokeTracker tracker;

    CHECK(tracker.Tick(successfulRenderer));
    CHECK(tracker.Tick(successfulRenderer));
    const Ant::Render::RenderSmokeSummary& summary = tracker.GetSummary();
    CHECK(summary.m_Frames == 2);
    CHECK(summary.m_Presented == 2);
    CHECK(summary.m_Draws == 4);
    CHECK(summary.m_Passes == 4);
    CHECK(successfulRenderer.m_CallCount == 2);

    FakeFrameSource failingRenderer({
        Ant::Render::RenderFrameResult{
            .m_Status = Ant::Status::Failure("graph execution failed"),
        },
    });
    CHECK_FALSE(tracker.Tick(failingRenderer));
    CHECK_FALSE(tracker.GetStatus());
    CHECK(tracker.GetStatus().GetError() == "graph execution failed");
    CHECK(tracker.GetSummary().m_Frames == 2);
}
