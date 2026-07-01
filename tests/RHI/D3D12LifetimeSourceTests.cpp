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

    CHECK(source.find("D3D12CommandList::~D3D12CommandList()") != std::string::npos);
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
    CHECK(commandQueueSource.find("DeferReferencedResources(fenceValue)") != std::string::npos);
}
