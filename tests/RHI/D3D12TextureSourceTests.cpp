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

TEST_CASE("D3D12 texture implements render target shader resource views", "[RHI][D3D12][Texture]")
{
    const std::string textureHeader = ReadD3D12PrivateSource("D3D12Texture.h");
    const std::string textureSource = ReadD3D12PrivateSource("D3D12Texture.cpp");

    CHECK(textureHeader.find("public Ant::RHI::IRHITexture") != std::string::npos);
    CHECK(textureHeader.find("GetShaderResourceView") != std::string::npos);
    CHECK(textureHeader.find("GetRenderTargetView") != std::string::npos);
    CHECK(textureHeader.find("D3D12DepthBuffer m_DepthBuffer") != std::string::npos);

    CHECK(textureSource.find("D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET") != std::string::npos);
    CHECK(textureSource.find("CreateRenderTargetView") != std::string::npos);
    CHECK(textureSource.find("CreateShaderResourceView") != std::string::npos);
    CHECK(textureSource.find("AllocateShaderResourceDescriptor") != std::string::npos);
    CHECK(textureSource.find("FreeShaderResourceDescriptor") != std::string::npos);
}

TEST_CASE("D3D12 device creates textures using the shared shader resource heap", "[RHI][D3D12][Texture]")
{
    const std::string deviceHeader = ReadD3D12PrivateSource("D3D12Device.h");
    const std::string deviceSource = ReadD3D12PrivateSource("D3D12Device.cpp");

    CHECK(deviceHeader.find("CreateTexture") != std::string::npos);
    CHECK(deviceHeader.find("AllocateShaderResourceDescriptor") != std::string::npos);
    CHECK(deviceHeader.find("FreeShaderResourceDescriptor") != std::string::npos);
    CHECK(deviceSource.find("std::make_unique<D3D12Texture>") != std::string::npos);
    CHECK(deviceSource.find("initInfo.SrvDescriptorHeap = m_ImGuiSrvDescriptorHeap.Get()") !=
        std::string::npos);
}

TEST_CASE("D3D12 command list supports texture render pass transitions", "[RHI][D3D12][Texture]")
{
    const std::string commandQueueHeader = ReadD3D12PrivateSource("D3D12CommandQueue.h");
    const std::string commandQueueSource = ReadD3D12PrivateSource("D3D12CommandQueue.cpp");

    CHECK(commandQueueHeader.find("BeginTextureRenderPass") != std::string::npos);
    CHECK(commandQueueHeader.find("EndTextureRenderPass") != std::string::npos);
    CHECK(commandQueueHeader.find("m_CurrentTextureRenderTarget") != std::string::npos);

    CHECK(commandQueueSource.find("CastTexture") != std::string::npos);
    CHECK(commandQueueSource.find("ResolveTextureRenderViewport") != std::string::npos);
    CHECK(commandQueueSource.find("D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE") != std::string::npos);
    CHECK(commandQueueSource.find("D3D12_RESOURCE_STATE_RENDER_TARGET") != std::string::npos);
    CHECK(commandQueueSource.find("texture.GetOrCreateDepthBuffer") != std::string::npos);
    CHECK(commandQueueSource.find("ClearRenderTargetView(rtv, color.data(), 0, nullptr)") !=
        std::string::npos);
}
