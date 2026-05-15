#include <Ant/RenderCore/FrameRenderContext.h>
#include <Ant/RenderCore/RenderFrame.h>

#include <catch_amalgamated.hpp>

namespace
{
    class TestSwapChain final : public Ant::RHI::IRHISwapChain
    {
    public:
        std::uint32_t GetCurrentBackBufferIndex() const override { return 0; }
        void Resize(std::uint32_t, std::uint32_t) override {}
        void Present(bool) override {}
    };

    class TestCommandList final : public Ant::RHI::IRHICommandList
    {
    public:
        void Begin() override {}
        void BeginSwapChainRenderPass(Ant::RHI::IRHISwapChain&, const Ant::RHI::ClearColor&) override {}
        void EndSwapChainRenderPass(Ant::RHI::IRHISwapChain&) override {}
        void End() override {}
    };
}

TEST_CASE("RenderFrame starts with zero frame statistics", "[RenderCore]")
{
    const Ant::Render::RenderFrame frame;

    CHECK(frame.GetFrameIndex() == 0);
    CHECK(frame.GetBackBufferIndex() == 0);
}

TEST_CASE("RenderFrame advances frame statistics", "[RenderCore]")
{
    Ant::Render::RenderFrame frame;

    frame.Advance(1);

    CHECK(frame.GetFrameIndex() == 1);
    CHECK(frame.GetBackBufferIndex() == 1);
}

TEST_CASE("FrameRenderContext stores current RHI frame objects", "[RenderCore]")
{
    TestCommandList commandList;
    TestSwapChain swapChain;

    const Ant::Render::FrameRenderContext context(commandList, swapChain);

    CHECK(context.m_CommandList == &commandList);
    CHECK(context.m_SwapChain == &swapChain);
}
