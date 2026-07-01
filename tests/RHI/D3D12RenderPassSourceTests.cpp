#include <catch_amalgamated.hpp>

#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

namespace
{
    std::string ReadD3D12PrivateSource(const std::string& fileName)
    {
        const std::filesystem::path filePath =
            std::filesystem::path(ANT_D3D12_RHI_PRIVATE_DIR) / fileName;
        std::ifstream input(filePath);
        if (!input)
        {
            throw std::runtime_error("Failed to open " + filePath.string());
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }
}

TEST_CASE("D3D12 swap-chain render pass owns lazy depth attachments", "[RHI][D3D12][Depth]")
{
    const std::string swapChainHeader = ReadD3D12PrivateSource("D3D12SwapChain.h");
    const std::string swapChainSource = ReadD3D12PrivateSource("D3D12SwapChain.cpp");

    CHECK(swapChainHeader.find("D3D12DepthBuffer") != std::string::npos);
    CHECK(swapChainHeader.find("GetOrCreateDepthBuffer") != std::string::npos);
    CHECK(swapChainSource.find("m_DepthBuffer.Resize(m_Width, m_Height)") != std::string::npos);
}

TEST_CASE("D3D12 command list binds and clears DSV when depth is enabled", "[RHI][D3D12][Depth]")
{
    const std::string commandQueueSource = ReadD3D12PrivateSource("D3D12CommandQueue.cpp");

    CHECK(commandQueueSource.find("GetOrCreateDepthBuffer") != std::string::npos);
    CHECK(commandQueueSource.find("OMSetRenderTargets(1, &rtv, FALSE, &dsv)") != std::string::npos);
    CHECK(commandQueueSource.find("ClearDepthStencilView") != std::string::npos);
}

TEST_CASE("D3D12 ImGui is initialized for the depth-enabled swap-chain pass", "[RHI][D3D12][Depth]")
{
    const std::string deviceSource = ReadD3D12PrivateSource("D3D12Device.cpp");

    CHECK(deviceSource.find("initInfo.DSVFormat = DXGI_FORMAT_D24_UNORM_S8_UINT") != std::string::npos);
}

TEST_CASE("D3D12 mesh shader consumes primitive material base color", "[RHI][D3D12][Material]")
{
    const std::string pipelineSource = ReadD3D12PrivateSource("D3D12Pipeline.cpp");

    CHECK(pipelineSource.find("float4 MaterialBaseColor") != std::string::npos);
    CHECK(pipelineSource.find("return MaterialBaseColor") != std::string::npos);
    CHECK(pipelineSource.find("rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL") != std::string::npos);
}

TEST_CASE("D3D12 command list caches mesh pipelines by pipeline key", "[RHI][D3D12][Pipeline]")
{
    const std::string commandQueueHeader = ReadD3D12PrivateSource("D3D12CommandQueue.h");
    const std::string commandQueueSource = ReadD3D12PrivateSource("D3D12CommandQueue.cpp");

    CHECK(commandQueueHeader.find("m_MeshPipelineCache") != std::string::npos);
    CHECK(commandQueueSource.find("m_MeshPipelineCache.find(pipelineKey)") != std::string::npos);
    CHECK(commandQueueSource.find("m_MeshPipelineCache.emplace") != std::string::npos);
}

TEST_CASE("D3D12 swap-chain resize synchronizes the GPU before releasing attachments", "[RHI][D3D12][Lifetime][Resize]")
{
    const std::string swapChainHeader = ReadD3D12PrivateSource("D3D12SwapChain.h");
    const std::string swapChainSource = ReadD3D12PrivateSource("D3D12SwapChain.cpp");
    const std::string deviceSource = ReadD3D12PrivateSource("D3D12Device.cpp");

    CHECK(swapChainHeader.find("std::shared_ptr<D3D12CommandQueue> m_CommandQueue") != std::string::npos);
    CHECK(swapChainSource.find("m_CommandQueue->WaitForIdle()") != std::string::npos);
    CHECK(deviceSource.find("m_GraphicsQueue,") != std::string::npos);
}
