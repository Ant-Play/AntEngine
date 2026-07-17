#include "FirstLightRenderer.h"

#include "RHISwapChain.h"

#include <catch_amalgamated.hpp>

#include <cstdint>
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
