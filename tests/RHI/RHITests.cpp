#include <Ant/RHI/RHI.h>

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
        void Begin() override { m_bBegan = true; }
        void BeginSwapChainRenderPass(Ant::RHI::IRHISwapChain&, const Ant::RHI::ClearColor&) override
        {
            m_bRenderPassActive = true;
        }
        void EndSwapChainRenderPass(Ant::RHI::IRHISwapChain&) override
        {
            m_bRenderPassActive = false;
        }
        void End() override { m_bEnded = true; }

        bool m_bBegan = false;
        bool m_bRenderPassActive = false;
        bool m_bEnded = false;
    };
}

TEST_CASE("RHI format metadata describes back buffer formats", "[RHI]")
{
    CHECK(Ant::RHI::GetFormatInfo(Ant::RHI::Format::B8G8R8A8Unorm).m_BytesPerPixel == 4);
    CHECK(Ant::RHI::GetFormatInfo(Ant::RHI::Format::R8G8B8A8Unorm).m_BytesPerPixel == 4);
    CHECK(Ant::RHI::GetFormatInfo(Ant::RHI::Format::D24UnormS8Uint).m_bIsDepthStencil);
}

TEST_CASE("RHI viewport desc carries dimensions and depth range", "[RHI]")
{
    const Ant::RHI::ViewportDesc viewport(1280.0f, 720.0f);

    CHECK(viewport.m_Width == Catch::Approx(1280.0f));
    CHECK(viewport.m_Height == Catch::Approx(720.0f));
    CHECK(viewport.m_MinDepth == Catch::Approx(0.0f));
    CHECK(viewport.m_MaxDepth == Catch::Approx(1.0f));
}

TEST_CASE("RHI clear color stores normalized rgba values", "[RHI]")
{
    const Ant::RHI::ClearColor color(0.1f, 0.2f, 0.3f, 1.0f);

    CHECK(color.m_R == Catch::Approx(0.1f));
    CHECK(color.m_G == Catch::Approx(0.2f));
    CHECK(color.m_B == Catch::Approx(0.3f));
    CHECK(color.m_A == Catch::Approx(1.0f));
}

TEST_CASE("RHI command list exposes swap-chain render pass boundaries", "[RHI]")
{
    TestSwapChain swapChain;
    TestCommandList commandList;

    commandList.Begin();
    commandList.BeginSwapChainRenderPass(swapChain, Ant::RHI::ClearColor(0.0f, 0.0f, 0.0f, 1.0f));
    CHECK(commandList.m_bBegan);
    CHECK(commandList.m_bRenderPassActive);

    commandList.EndSwapChainRenderPass(swapChain);
    commandList.End();

    CHECK_FALSE(commandList.m_bRenderPassActive);
    CHECK(commandList.m_bEnded);
}
