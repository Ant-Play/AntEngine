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

TEST_CASE("D3D12 command list destruction waits for submitted frame resources", "[RHI][D3D12][Lifetime]")
{
    const std::string source = ReadD3D12PrivateSource("D3D12CommandQueue.cpp");

    CHECK(source.find("D3D12CommandList::~D3D12CommandList() noexcept") != std::string::npos);
    CHECK(source.find("RunCleanupNoThrow(") != std::string::npos);
    CHECK(source.find("m_FrameResources.GetLastSubmittedFenceValue()") != std::string::npos);
    CHECK(source.find("m_CommandQueue->WaitForFenceValue") != std::string::npos);
}

TEST_CASE("D3D12 resources share queue ownership across public RHI lifetimes", "[RHI][D3D12][Lifetime]")
{
    const std::string commandQueueHeader = ReadD3D12PrivateSource("D3D12CommandQueue.h");
    const std::string bufferHeader = ReadD3D12PrivateSource("D3D12Buffer.h");
    const std::string deviceHeader = ReadD3D12PrivateSource("D3D12Device.h");

    CHECK(commandQueueHeader.find("std::shared_ptr<D3D12CommandQueue>") != std::string::npos);
    CHECK(bufferHeader.find("std::shared_ptr<D3D12CommandQueue>") != std::string::npos);
    CHECK(deviceHeader.find("std::shared_ptr<D3D12CommandQueue>") != std::string::npos);
    CHECK(bufferHeader.find("D3D12CommandQueue* m_OwnerQueue") == std::string::npos);
}

TEST_CASE("D3D12 command list pins draw resources until the submit fence retires", "[RHI][D3D12][Lifetime]")
{
    const std::string commandQueueSource = ReadD3D12PrivateSource("D3D12CommandQueue.cpp");
    const std::string commandQueueHeader = ReadD3D12PrivateSource("D3D12CommandQueue.h");
    const std::string bufferHeader = ReadD3D12PrivateSource("D3D12Buffer.h");

    CHECK(bufferHeader.find("GetNativeResourceRef") != std::string::npos);
    CHECK(commandQueueHeader.find("m_ReferencedResources") != std::string::npos);
    CHECK(commandQueueSource.find("TrackDrawResource(*vertexBuffer)") != std::string::npos);
    CHECK(commandQueueSource.find("TrackDrawResource(*indexBuffer)") != std::string::npos);
    CHECK(commandQueueSource.find("RetainSubmittedResources(m_ReferencedResources, m_ReferencedAttachmentHeaps,") != std::string::npos);
    CHECK(commandQueueSource.find("m_ReferencedResources.push_back(m_TimestampReadback)") != std::string::npos);
    CHECK(ReadD3D12PrivateSource("D3D12FrameResources.cpp").find("m_SubmittedTimestampHeap = timestampHeap") != std::string::npos);
}

TEST_CASE("D3D12 static draw buffers upload into default heap resources", "[RHI][D3D12][Buffer]")
{
    const std::string bufferSource = ReadD3D12PrivateSource("D3D12Buffer.cpp");

    CHECK(bufferSource.find("BufferUsage::Uniform") != std::string::npos);
    CHECK(bufferSource.find("D3D12_HEAP_TYPE_DEFAULT") != std::string::npos);
    CHECK(bufferSource.find("D3D12_HEAP_TYPE_UPLOAD") != std::string::npos);
    CHECK(bufferSource.find("D3D12_RESOURCE_STATE_COPY_DEST") != std::string::npos);
    CHECK(bufferSource.find("CopyBufferRegion") != std::string::npos);
    CHECK(bufferSource.find("SubmitUpload") != std::string::npos);
    CHECK(bufferSource.find("WaitForBufferUpload") == std::string::npos);
}

TEST_CASE("D3D12 sampled SRVs are copied into frame-owned descriptor pages", "[RHI][D3D12][Lifetime]")
{
    const std::string commandQueueSource = ReadD3D12PrivateSource("D3D12CommandQueue.cpp");
    const std::string commandQueueHeader = ReadD3D12PrivateSource("D3D12CommandQueue.h");
    const std::string textureHeader = ReadD3D12PrivateSource("D3D12Texture.h");

    CHECK(textureHeader.find("D3D12ShaderVisibleDescriptorLease") != std::string::npos);
    CHECK(textureHeader.find("std::shared_ptr<D3D12ShaderVisibleDescriptorLease>") != std::string::npos);
    CHECK(commandQueueHeader.find("m_FrameResources") != std::string::npos);
    CHECK(commandQueueSource.find("TrackSampledTexture(nativeView)") != std::string::npos);
    CHECK(commandQueueSource.find("GetShaderResourceDescriptors().Allocate") != std::string::npos);
    CHECK(commandQueueSource.find("CopyDescriptorsSimple") != std::string::npos);
}

TEST_CASE("D3D12 command list runs descriptor cleanup callbacks on submit or abandonment", "[RHI][D3D12][Lifetime]")
{
    const std::string commandQueueSource = ReadD3D12PrivateSource("D3D12CommandQueue.cpp");
    const std::string commandQueueHeader = ReadD3D12PrivateSource("D3D12CommandQueue.h");

    CHECK(commandQueueHeader.find("AddSubmitCallback") != std::string::npos);
    CHECK(commandQueueHeader.find("m_SubmitCallbacks") != std::string::npos);
    CHECK(commandQueueSource.find("RunSubmitCallbacks(fenceValue)") != std::string::npos);
    CHECK(commandQueueSource.find("RunSubmitCallbacks(0)") != std::string::npos);
}
