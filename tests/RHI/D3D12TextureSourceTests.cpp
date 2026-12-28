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

    std::string ReadShaderSource(const std::string& fileName)
    {
        const std::filesystem::path filePath =
            std::filesystem::path(ANT_SHADER_SOURCE_DIR) / fileName;
        std::ifstream input(filePath);
        if (!input)
        {
            throw std::runtime_error("Failed to open " + filePath.string());
        }

        return std::string(
            std::istreambuf_iterator<char>(input),
            std::istreambuf_iterator<char>());
    }

    std::string ReadRhiPublicSource(const std::string& fileName)
    {
        const std::filesystem::path filePath =
            std::filesystem::path(ANT_RHI_PUBLIC_DIR) / fileName;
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
    CHECK(textureHeader.find("D3D12ShaderResourceView") != std::string::npos);
    CHECK(textureHeader.find("GetDefaultShaderResourceView") != std::string::npos);
    CHECK(textureHeader.find("GetRenderTargetView") != std::string::npos);
    CHECK(textureHeader.find("D3D12DepthBuffer m_DepthBuffer") != std::string::npos);

    CHECK(textureSource.find("D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET") != std::string::npos);
    CHECK(textureSource.find("CreateRenderTargetView") != std::string::npos);
    CHECK(textureSource.find("CreateShaderResourceView") != std::string::npos);
    CHECK(textureSource.find("AllocateShaderResourceDescriptor") != std::string::npos);
    CHECK(textureSource.find("FreeShaderResourceDescriptor") != std::string::npos);
}

TEST_CASE("D3D12 device separates renderer and ImGui shader resource allocators", "[RHI][D3D12][Texture]")
{
    const std::string deviceHeader = ReadD3D12PrivateSource("D3D12Device.h");
    const std::string deviceSource = ReadD3D12PrivateSource("D3D12Device.cpp");
    const std::string allocatorHeader =
        ReadD3D12PrivateSource("D3D12ShaderVisibleDescriptorAllocator.h");

    CHECK(deviceHeader.find("CreateTexture") != std::string::npos);
    CHECK(deviceHeader.find("D3D12ShaderVisibleDescriptorAllocator") != std::string::npos);
    CHECK(deviceHeader.find("m_RendererSrvAllocator") != std::string::npos);
    CHECK(deviceHeader.find("m_ImGuiSrvAllocator") != std::string::npos);
    CHECK(deviceHeader.find("m_ImGuiSrvDescriptorHeap") == std::string::npos);
    CHECK(deviceHeader.find("AllocateShaderResourceDescriptor") != std::string::npos);
    CHECK(deviceHeader.find("FreeShaderResourceDescriptor") != std::string::npos);
    CHECK(deviceSource.find("Ant::MakeUnique<D3D12Texture>") != std::string::npos);
    CHECK(deviceSource.find("m_RendererSrvAllocator->Initialize") != std::string::npos);
    CHECK(deviceSource.find("m_ImGuiSrvAllocator.Initialize") != std::string::npos);
    CHECK(deviceSource.find("initInfo.SrvDescriptorHeap = m_ImGuiSrvAllocator.GetHeap()") !=
        std::string::npos);
    CHECK(deviceSource.find("m_ImGuiSrvDescriptorHeap") == std::string::npos);
    CHECK(allocatorHeader.find("D3D12ShaderVisibleDescriptorAllocator") != std::string::npos);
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
    CHECK(commandQueueSource.find("void D3D12CommandList::Transition") != std::string::npos);
    CHECK(commandQueueSource.find("ResourceTransitionDesc") != std::string::npos);
    CHECK(commandQueueSource.find("ToD3D12ResourceState") != std::string::npos);
    CHECK(commandQueueSource.find("color->GetOrCreateDepthBuffer") != std::string::npos);
    CHECK(commandQueueSource.find("ClearRenderTargetView(rtv, color.data(), 0, nullptr)") !=
        std::string::npos);
}

TEST_CASE("D3D12 base-pass pipeline consumes a precompiled shader artifact", "[RHI][D3D12][Pipeline]")
{
    const std::string pipelineSource = ReadD3D12PrivateSource("D3D12Pipeline.cpp");
    const std::string shaderSource = ReadShaderSource("BasePass.ash");

    CHECK(pipelineSource.find("constexpr const char* MeshShaderSource = R\"(") == std::string::npos);
    CHECK(pipelineSource.find("LoadBuiltinShaderBytecode") != std::string::npos);
    CHECK(pipelineSource.find("D3DCompile") == std::string::npos);
    CHECK(shaderSource.find("float2 UV : TEXCOORD0") != std::string::npos);
    CHECK(shaderSource.find("float3 Normal : NORMAL") != std::string::npos);
    CHECK(shaderSource.find("Texture2D<float4> AlbedoTexture") != std::string::npos);
    CHECK(shaderSource.find("AlbedoTexture.Sample") != std::string::npos);
    CHECK(shaderSource.find("ANT_TEXTURED_BASE_COLOR") != std::string::npos);
    CHECK(shaderSource.find("cbuffer ForwardLightUniformData : register(b2)") != std::string::npos);
    CHECK(shaderSource.find("LightDirectionAndEnabled") != std::string::npos);
    CHECK(shaderSource.find("LightColorAndIntensity") != std::string::npos);
    CHECK(shaderSource.find("saturate(dot") != std::string::npos);
}

TEST_CASE("D3D12 mesh pipeline exposes texture sampling bindings", "[RHI][D3D12][Pipeline]")
{
    const std::string pipelineHeader = ReadD3D12PrivateSource("D3D12Pipeline.h");
    const std::string pipelineSource = ReadD3D12PrivateSource("D3D12Pipeline.cpp");
    const std::string commandQueueSource = ReadD3D12PrivateSource("D3D12CommandQueue.cpp");

    CHECK(pipelineHeader.find("m_bTextured") != std::string::npos);
    CHECK(pipelineSource.find("D3D12_DESCRIPTOR_RANGE_TYPE_SRV") != std::string::npos);
    CHECK(pipelineSource.find("D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER") != std::string::npos);
    CHECK(pipelineSource.find("D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT") != std::string::npos);
    CHECK(pipelineSource.find("SetGraphicsRootConstantBufferView(2") != std::string::npos);
    CHECK(pipelineSource.find("SetGraphicsRootDescriptorTable") != std::string::npos);
    CHECK(pipelineSource.find("StaticMeshVertexElements") != std::string::npos);
    CHECK(commandQueueSource.find("SetDescriptorHeaps") != std::string::npos);
    CHECK(commandQueueSource.find("TrackSampledTexture") != std::string::npos);
}

TEST_CASE("D3D12 texture creation uploads initial CPU pixels", "[RHI][D3D12][Texture]")
{
    const std::string textureHeader = ReadD3D12PrivateSource("D3D12Texture.h");
    const std::string textureSource = ReadD3D12PrivateSource("D3D12Texture.cpp");

    CHECK(textureHeader.find("UploadInitialData") != std::string::npos);
    CHECK(textureSource.find("TextureInitialData") != std::string::npos);
    CHECK(textureSource.find("GetCopyableFootprints") != std::string::npos);
    CHECK(textureSource.find("CopyTextureRegion") != std::string::npos);
    CHECK(textureSource.find("D3D12_RESOURCE_STATE_COPY_DEST") != std::string::npos);
    CHECK(textureSource.find("m_OwnerQueue->SubmitUpload") != std::string::npos);
}

TEST_CASE("D3D12 texture readback remains a private visual verification helper", "[RHI][D3D12][Texture]")
{
    const std::string textureHeader = ReadD3D12PrivateSource("D3D12Texture.h");
    const std::string textureSource = ReadD3D12PrivateSource("D3D12Texture.cpp");
    const std::string rhiDeviceHeader = ReadRhiPublicSource("RHIDevice.h");
    const std::string rhiResourceHeader = ReadRhiPublicSource("RHIResource.h");

    CHECK(textureHeader.find("D3D12TextureReadback") != std::string::npos);
    CHECK(textureHeader.find("ReadbackPixels") != std::string::npos);
    CHECK(textureSource.find("D3D12_HEAP_TYPE_READBACK") != std::string::npos);
    CHECK(textureSource.find("D3D12_RESOURCE_STATE_COPY_SOURCE") != std::string::npos);
    CHECK(textureSource.find("CopyTextureRegion") != std::string::npos);
    CHECK(textureSource.find("GetCopyableFootprints") != std::string::npos);
    CHECK(textureSource.find("Signal D3D12 texture readback fence") != std::string::npos);
    CHECK(rhiDeviceHeader.find("Readback") == std::string::npos);
    CHECK(rhiResourceHeader.find("Readback") == std::string::npos);
}

TEST_CASE("D3D12 transitions reject foreign resources before no-op early outs", "[RHI][D3D12][Texture]")
{
    const std::string commandQueueSource = ReadD3D12PrivateSource("D3D12CommandQueue.cpp");

    const std::size_t transitionBody =
        commandQueueSource.find("void D3D12CommandList::Transition");
    REQUIRE(transitionBody != std::string::npos);

    // The fast cast is valid only for final native types with identical RTTI.
    // Keep the checked slow path for other backends and cross-module RTTI.
    const auto guard = commandQueueSource.find("static_assert(std::is_final_v<Native>)");
    const auto exact = commandQueueSource.find("&typeid(*resource) == &typeid(Native)", guard);
    const auto fast = commandQueueSource.find("static_cast<Native*>(resource)", exact);
    const auto fallback = commandQueueSource.find("dynamic_cast<Native*>(resource)", fast);
    REQUIRE(fallback < transitionBody);
    const std::size_t textureCast =
        commandQueueSource.find("CheckedResource<D3D12Texture>(desc.m_Resource)", transitionBody);
    const std::size_t bufferCast =
        commandQueueSource.find("CheckedResource<D3D12Buffer>(desc.m_Resource)", transitionBody);
    const std::size_t foreignThrow =
        commandQueueSource.find("D3D12 transition received a resource from another backend", transitionBody);
    REQUIRE(textureCast != std::string::npos);
    REQUIRE(bufferCast != std::string::npos);
    REQUIRE(foreignThrow != std::string::npos);
    CHECK(textureCast < bufferCast);
    CHECK(bufferCast < foreignThrow);
}

TEST_CASE("D3D12 textures expose public RHI access metadata", "[RHI][D3D12][Texture]")
{
    const std::string textureHeader = ReadD3D12PrivateSource("D3D12Texture.h");
    const std::string textureSource = ReadD3D12PrivateSource("D3D12Texture.cpp");

    CHECK(textureHeader.find("GetCurrentAccess() const noexcept override") != std::string::npos);
    CHECK(textureHeader.find("SetCurrentAccess(Ant::RHI::ResourceAccess access)") != std::string::npos);
    CHECK(textureHeader.find("D3D12ResourceAccessState") != std::string::npos);
    CHECK(textureSource.find("ResourceAccess::ShaderResource") != std::string::npos);
    CHECK(textureSource.find("ResourceAccess::Unknown") != std::string::npos);
}

TEST_CASE("D3D12 native texture resources and frame copy descriptors follow separate lifetimes", "[RHI][D3D12][Texture][Lifetime]")
{
    const std::string textureHeader = ReadD3D12PrivateSource("D3D12Texture.h");
    const std::string textureSource = ReadD3D12PrivateSource("D3D12Texture.cpp");
    const std::string deviceHeader = ReadD3D12PrivateSource("D3D12Device.h");
    const std::string deviceSource = ReadD3D12PrivateSource("D3D12Device.cpp");
    const std::string depthHeader = ReadD3D12PrivateSource("D3D12DepthBuffer.h");
    const std::string depthSource = ReadD3D12PrivateSource("D3D12DepthBuffer.cpp");

    CHECK(textureHeader.find("std::shared_ptr<D3D12CommandQueue> m_OwnerQueue") != std::string::npos);
    CHECK(textureSource.find("m_OwnerQueue->DeferredDelete") != std::string::npos);
    CHECK(textureSource.find("m_Owner->Free(m_Descriptor)") != std::string::npos);
    CHECK(deviceHeader.find("std::shared_ptr<D3D12ShaderVisibleDescriptorAllocator> m_RendererSrvAllocator") !=
        std::string::npos);
    CHECK(deviceSource.find("Create renderer CPU SRV descriptor heap") != std::string::npos);
    CHECK(deviceSource.find("m_GraphicsQueue->GetCompletedFenceValue()") != std::string::npos);
    CHECK(depthHeader.find("std::shared_ptr<D3D12CommandQueue> m_OwnerQueue") != std::string::npos);
    CHECK(depthSource.find("ReleaseResources()") != std::string::npos);
    CHECK(depthSource.find("m_OwnerQueue->DeferredDelete") != std::string::npos);
}
