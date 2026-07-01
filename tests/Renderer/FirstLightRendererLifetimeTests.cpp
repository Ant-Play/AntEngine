#include <catch_amalgamated.hpp>

#include <fstream>
#include <stdexcept>
#include <string>

namespace
{
    std::string ReadFirstLightRendererSource()
    {
        std::ifstream input(std::string(ANT_RENDERER_PRIVATE_DIR) + "/FirstLightRenderer.cpp");
        if (!input)
        {
            throw std::runtime_error("Failed to open FirstLightRenderer.cpp");
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ExtractFunctionBody(
        const std::string& source,
        const std::string& beginMarker,
        const std::string& endMarker)
    {
        const std::size_t begin = source.find(beginMarker);
        REQUIRE(begin != std::string::npos);

        const std::size_t end = source.find(endMarker, begin);
        REQUIRE(end != std::string::npos);
        return source.substr(begin, end - begin);
    }
}

TEST_CASE("FirstLightRenderer does not wait for idle during normal RenderFrame", "[Renderer][Lifetime]")
{
    const std::string source = ReadFirstLightRendererSource();

    const std::string renderFrameBody = ExtractFunctionBody(
        source,
        "void FirstLightRenderer::RenderFrame()",
        "bool FirstLightRenderer::HandleRawWindowMessage");
    const std::string shutdownBody = ExtractFunctionBody(
        source,
        "void FirstLightRenderer::Shutdown()",
        "const std::string& FirstLightRenderer::GetAdapterName()");

    CHECK(renderFrameBody.find("WaitForIdle()") == std::string::npos);
    CHECK(shutdownBody.find("WaitForIdle()") != std::string::npos);
}

TEST_CASE("FirstLightRenderer enables depth in the normal swap-chain render pass", "[Renderer][Depth]")
{
    const std::string source = ReadFirstLightRendererSource();
    const std::string renderFrameBody = ExtractFunctionBody(
        source,
        "void FirstLightRenderer::RenderFrame()",
        "bool FirstLightRenderer::HandleRawWindowMessage");

    CHECK(renderFrameBody.find("SwapChainRenderPassDesc") != std::string::npos);
    CHECK(renderFrameBody.find("m_DepthAttachment.m_bEnabled = true") != std::string::npos);
    CHECK(renderFrameBody.find("BeginSwapChainRenderPass(*m_SwapChain, renderPassDesc)") != std::string::npos);
}
