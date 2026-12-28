#include "D3D12CommandQueue.h"
#include "D3D12Buffer.h"
#include "D3D12Device.h"
#include "D3D12RHI.h"
#include "D3D12Texture.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <vector>

TEST_CASE("D3D12 uploads an HDR mip chain larger than an upload page without truncating rows",
    "[RHI][D3D12][Texture][UploadPressure][Validation]")
{
    using namespace Ant::RHI;
    using namespace Ant::D3D12;
    auto device = CreateD3D12Device({.m_bRequireValidation = true});
    auto& queue = dynamic_cast<D3D12CommandQueue&>(device->GetGraphicsQueue());
    constexpr std::uint32_t levels = 5;
    // Larger than 128 MiB even before the tail. The first row of each slice
    // has a different non-trivial pattern, including a non-aligned source pitch.
    const TextureDesc desc{.m_Width = 2049, .m_Height = 8193, .m_Format = Format::R16G16B16A16Float,
        .m_Usage = TextureUsage::ShaderResource, .m_DebugName = "OversizedHDR", .m_MipLevels = levels};
    std::array<TextureSubresourceData, levels> inputs;
    std::array<std::vector<std::uint8_t>, levels> pixels;
    for (std::uint32_t m = 0; m < levels; ++m)
    {
        const auto bytes = (desc.m_Width >> m) * 8u;
        const auto height = desc.m_Height >> m;
        const auto pitch = bytes + 13u;
        auto& p = pixels[m];
        p.resize(pitch * height, 0x9a);
        for (std::uint32_t y = 0; y < height; ++y)
        {
            auto* row = p.data() + y * pitch;
            std::memset(row, static_cast<int>((y * 19u + m) & 255u), bytes);
            std::memcpy(row, &y, sizeof(y));
            std::memcpy(row + bytes - sizeof(y), &y, sizeof(y));
        }
        inputs[m] = {p.data(), p.size(), pitch};
    }
    const auto start = queue.GetLastSubmittedFenceValue();
    const TextureInitialData initial{.m_Subresources = inputs};
    auto texture = device->CreateTexture(desc, &initial);
    REQUIRE(texture);
    const auto dependency = texture->GetUploadDependency();
    CHECK(dependency.m_Queue == &queue);
    CHECK(dependency.m_FenceValue == queue.GetLastSubmittedFenceValue());
    CHECK(dependency.m_FenceValue > start + 1);
    CHECK(queue.GetUploadPageCount() <= D3D12UploadPages::MaxPages);
    auto& native = dynamic_cast<D3D12Texture&>(*texture);
    for (std::uint32_t m = 0; m < levels; ++m)
    {
        CAPTURE(m);
        REQUIRE(texture->GetMipAccess(m) == ResourceAccess::ShaderResource);
        const auto copy = native.ReadbackPixels(m);
        REQUIRE(copy.m_Height == desc.m_Height >> m);
        REQUIRE(copy.m_Width == desc.m_Width >> m);
        for (unsigned y = 0; y < copy.m_Height; ++y)
        {
            REQUIRE(std::memcmp(copy.m_Pixels.data() + y * copy.m_RowPitchInBytes,
                pixels[m].data() + y * inputs[m].m_RowPitchInBytes, copy.m_Width * 8u) == 0);
        }
    }
    CHECK(device->CheckValidationErrors());
}

TEST_CASE("D3D12 streams an exact mip chain under a bounded staging allocation", "[RHI][D3D12][Texture][StreamedUpload][Validation]")
{
    using namespace Ant::RHI;
    auto device = Ant::D3D12::CreateD3D12Device({.m_bRequireValidation = true});
    auto& queue = device->GetGraphicsQueue();
    auto& nativeQueue = dynamic_cast<Ant::D3D12::D3D12CommandQueue&>(queue);
    const auto format = GENERATE(Format::R8G8B8A8Unorm, Format::R8G8B8A8Srgb, Format::R16G16B16A16Float);
    constexpr std::uint32_t MipLevels = 6;
    const TextureDesc desc{.m_Width = 137, .m_Height = 73, .m_Format = format,
        .m_Usage = TextureUsage::ShaderResource, .m_DebugName = "StreamedMipReadback", .m_MipLevels = MipLevels};
    const auto pixelBytes = GetFormatInfo(format).m_BytesPerPixel;
    std::array<std::vector<std::uint8_t>, MipLevels> source;
    std::array<std::uint32_t, MipLevels> pitches;
    std::uint64_t expectedBytes = 0;
    for (std::uint32_t mip = 0; mip < MipLevels; ++mip)
    {
        const auto width = desc.m_Width >> mip;
        const auto height = desc.m_Height >> mip;
        const auto rowBytes = width * pixelBytes;
        pitches[mip] = rowBytes + 13;
        source[mip].resize(pitches[mip] * height, 0xe7);
        for (std::uint32_t y = 0; y < height; ++y)
            for (std::uint32_t i = 0; i < rowBytes; ++i)
                source[mip][y * pitches[mip] + i] = static_cast<std::uint8_t>(17 * mip + 23 * y + i * 3 + i / 5);
        expectedBytes += rowBytes * height;
    }

    const auto previousFence = nativeQueue.GetLastSubmittedFenceValue();
    auto upload = [&] {
        std::array<TextureSubresourceData, MipLevels> inputs;
        for (std::uint32_t mip = 0; mip < MipLevels; ++mip)
            inputs[mip] = {source[mip].data(), source[mip].size(), pitches[mip]};
        return device->BeginStreamedTextureUpload(desc, {.m_Subresources = inputs});
    }();
    REQUIRE(upload);
    CHECK(nativeQueue.GetLastSubmittedFenceValue() == previousFence);
    CHECK_FALSE(upload->TakeTexture());
    CHECK(upload->Advance(pixelBytes - 1).m_StagingBytes == 0);

    std::uint64_t transferredBytes = 0;
    Ant::UniquePtr<IRHITexture> texture;
    for (std::uint32_t step = 0; step < 256 && !texture; ++step)
    {
        // First split in X, then exercise padded multi-row and multi-mip footprints.
        const std::uint64_t budget = step == 0 ? 137 : 4093;
        const auto copied = upload->Advance(budget);
        REQUIRE(copied.m_PayloadBytes > 0);
        CHECK(copied.m_PayloadBytes <= copied.m_StagingBytes);
        CHECK(copied.m_StagingBytes <= budget);
        transferredBytes += copied.m_PayloadBytes;
        texture = upload->TakeTexture();
        if (!texture)
            CHECK(transferredBytes < expectedBytes);
    }
    REQUIRE(texture);
    CHECK(transferredBytes == expectedBytes);
    CHECK(texture->GetUploadDependency().m_Queue == &queue);
    CHECK(texture->GetUploadDependency().m_FenceValue > previousFence);
    CHECK(upload->Advance(4093).m_StagingBytes == 0);
    CHECK_FALSE(upload->TakeTexture());

    auto& nativeTexture = dynamic_cast<Ant::D3D12::D3D12Texture&>(*texture);
    for (std::uint32_t mip = 0; mip < MipLevels; ++mip)
    {
        CAPTURE(mip);
        CHECK(texture->GetMipAccess(mip) == ResourceAccess::ShaderResource);
        const auto actual = nativeTexture.ReadbackPixels(mip);
        REQUIRE(actual.m_Width == desc.m_Width >> mip);
        REQUIRE(actual.m_Height == desc.m_Height >> mip);
        for (std::uint32_t y = 0; y < actual.m_Height; ++y)
        {
            CAPTURE(y);
            CHECK(std::memcmp(actual.m_Pixels.data() + y * actual.m_RowPitchInBytes,
                source[mip].data() + y * pitches[mip], actual.m_Width * pixelBytes) == 0);
        }
    }
    CHECK(device->CheckValidationErrors());
}

TEST_CASE("D3D12 cancels partial texture copies while their graphics fence is pending", "[RHI][D3D12][Texture][StreamedUpload][Validation]")
{
    using namespace Ant::D3D12;
    using namespace Ant::RHI;
    auto device = CreateD3D12Device({.m_bRequireValidation = true});
    auto& nativeDevice = dynamic_cast<D3D12Device&>(*device);
    auto& queue = dynamic_cast<D3D12CommandQueue&>(device->GetGraphicsQueue());
    struct GraphicsGate
    {
        ComPtr<ID3D12Fence> m_Fence;
        ~GraphicsGate() { if (m_Fence) (void)m_Fence->Signal(1); }
    } gate;
    REQUIRE(SUCCEEDED(nativeDevice.GetNativeDevice()->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate.m_Fence))));
    REQUIRE(SUCCEEDED(queue.GetNativeQueue()->Wait(gate.m_Fence.Get(), 1)));

    const TextureDesc desc{.m_Width = 512, .m_Height = 32, .m_Format = Format::R8G8B8A8Unorm,
        .m_Usage = TextureUsage::ShaderResource, .m_DebugName = "CancelStreamedTexture"};
    std::vector<std::uint8_t> bytes(512 * 32 * 4, 0x39);
    const TextureInitialData initial{.m_Data = bytes.data(), .m_SizeInBytes = bytes.size(), .m_RowPitchInBytes = 512 * 4};
    auto canceled = device->BeginStreamedTextureUpload(desc, initial);
    REQUIRE(canceled);
    CHECK(canceled->Advance(4096).m_PayloadBytes == 4096);
    CHECK_FALSE(canceled->TakeTexture());
    CHECK(queue.GetCompletedFenceValue() < queue.GetLastSubmittedFenceValue());
    const auto pending = queue.GetPendingDeletionCount();
    canceled.reset();
    CHECK(queue.GetPendingDeletionCount() == pending + 1);

    REQUIRE(SUCCEEDED(gate.m_Fence->Signal(1)));
    queue.WaitForIdle();
    CHECK(queue.GetPendingDeletionCount() == 0);

    // The next job gets a clean destination and can upload different data to every texel.
    std::ranges::fill(bytes, 0x6f);
    auto retry = device->BeginStreamedTextureUpload(desc, initial);
    REQUIRE(retry);
    CHECK(retry->Advance(bytes.size()).m_PayloadBytes == bytes.size());
    auto texture = retry->TakeTexture();
    REQUIRE(texture);
    const auto actual = ReadbackTexturePixels(*texture);
    CHECK(actual.m_Pixels == bytes);
    CHECK(device->CheckValidationErrors());
}

TEST_CASE("D3D12 shader resource views can populate another shader-visible descriptor under validation", "[RHI][D3D12][Texture][Validation]")
{
    Ant::RHI::DeviceDesc desc;
    desc.m_bEnableDebugLayer = true;
    desc.m_bRequireValidation = true;

    Ant::UniquePtr<Ant::RHI::IRHIDevice> deviceBase =
        Ant::D3D12::CreateD3D12Device(desc);
    auto* device = dynamic_cast<Ant::D3D12::D3D12Device*>(deviceBase.get());
    REQUIRE(device != nullptr);
    REQUIRE(device->IsValidationAvailable());

    Ant::UniquePtr<Ant::RHI::IRHITexture> textureBase = device->CreateTexture(
        Ant::RHI::TextureDesc{
            .m_Width = 4,
            .m_Height = 4,
            .m_Format = Ant::RHI::Format::R8G8B8A8Unorm,
            .m_Usage = Ant::RHI::TextureUsage::ShaderResource,
            .m_DebugName = "DescriptorWrite.Validation",
        });
    auto* texture = dynamic_cast<Ant::D3D12::D3D12Texture*>(textureBase.get());
    REQUIRE(texture != nullptr);
    const auto* view = dynamic_cast<const Ant::D3D12::D3D12ShaderResourceView*>(
        texture->GetDefaultShaderResourceView());
    REQUIRE(view != nullptr);

    const Ant::D3D12::D3D12ShaderVisibleDescriptor destination =
        device->AllocateShaderResourceDescriptor();
    view->WriteDescriptor(device->GetNativeDevice(), destination.m_Cpu);

    CHECK(device->CheckValidationErrors());
    device->FreeShaderResourceDescriptor(destination);
}

TEST_CASE("D3D12 command list submission state requires a closed unsubmitted recording", "[RHI][D3D12][Lifetime]")
{
    Ant::D3D12::D3D12CommandListSubmissionState state;

    CHECK_NOTHROW(state.ValidateCanBegin());
    CHECK_THROWS_AS(state.ValidateReadyForSubmit(), std::runtime_error);

    state.MarkRecording();

    CHECK_THROWS_AS(state.ValidateCanBegin(), std::runtime_error);
    CHECK_THROWS_AS(state.ValidateReadyForSubmit(), std::runtime_error);

    state.MarkReadyForSubmit();

    CHECK_NOTHROW(state.ValidateReadyForSubmit());
    CHECK_THROWS_AS(state.ValidateCanBegin(), std::runtime_error);

    state.MarkSubmitted();

    CHECK_NOTHROW(state.ValidateCanBegin());
    CHECK_THROWS_AS(state.ValidateReadyForSubmit(), std::runtime_error);
}

TEST_CASE("D3D12 command queue validates submissions and idles behind a fresh fence", "[RHI][D3D12][Lifetime]")
{
    Ant::RHI::DeviceDesc desc;
    desc.m_bEnableDebugLayer = false;
    desc.m_bEnableGpuValidation = false;

    Ant::UniquePtr<Ant::RHI::IRHIDevice> device = Ant::D3D12::CreateD3D12Device(desc);
    Ant::UniquePtr<Ant::RHI::IRHICommandList> commandList = device->CreateCommandList();
    Ant::RHI::IRHICommandQueue& queue = device->GetGraphicsQueue();
    auto* d3d12Queue = dynamic_cast<Ant::D3D12::D3D12CommandQueue*>(&queue);
    REQUIRE(d3d12Queue != nullptr);

    commandList->Begin();

    CHECK(d3d12Queue->GetLastSubmittedFenceValue() == 0u);
    CHECK_THROWS_AS(queue.Execute(*commandList), std::runtime_error);
    CHECK(d3d12Queue->GetLastSubmittedFenceValue() == 0u);

    commandList->End();

    const std::uint64_t submittedFenceValue = queue.Execute(*commandList);
    CHECK(submittedFenceValue > 0u);
    CHECK(d3d12Queue->GetLastSubmittedFenceValue() == submittedFenceValue);

    CHECK_THROWS_AS(queue.Execute(*commandList), std::runtime_error);
    CHECK(d3d12Queue->GetLastSubmittedFenceValue() == submittedFenceValue);

    queue.WaitForIdle();
    CHECK(d3d12Queue->GetLastSubmittedFenceValue() > submittedFenceValue);
    CHECK(
        d3d12Queue->GetCompletedFenceValue() ==
        d3d12Queue->GetLastSubmittedFenceValue());
}

TEST_CASE("D3D12 best-effort cleanup contains exceptions", "[RHI][D3D12][Lifetime]")
{
    bool attempted = false;
    CHECK_NOTHROW(Ant::D3D12::RunCleanupNoThrow(
        [&attempted]()
        {
            attempted = true;
            throw std::runtime_error("injected cleanup failure");
        }));
    CHECK(attempted);
}

TEST_CASE("D3D12 can retry a rejected texture pass and retain its attachments through submission",
    "[RHI][D3D12][Lifetime][Validation]")
{
    Ant::RHI::DeviceDesc deviceDesc;
    deviceDesc.m_bRequireValidation = true;
    auto device = Ant::D3D12::CreateD3D12Device(deviceDesc);
    auto commands = device->CreateCommandList();
    auto color = device->CreateTexture(Ant::RHI::TextureDesc{
        .m_Width = 4,
        .m_Height = 4,
        .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
        .m_Usage = Ant::RHI::TextureUsage::RenderTarget | Ant::RHI::TextureUsage::ShaderResource,
    });
    const auto initialAccess = color->GetCurrentAccess();
    Ant::RHI::TextureRenderPassDesc pass;
    pass.m_ColorTarget = color.Get();
    pass.m_DepthAttachment.m_bEnabled = true;
    pass.m_DepthAttachment.m_Format = Ant::RHI::Format::R8G8B8A8Unorm;
    commands->Begin();
    CHECK_THROWS_AS(commands->BeginTextureRenderPass(pass), std::runtime_error);
    CHECK(color->GetCurrentAccess() == initialAccess);
    pass.m_DepthAttachment.m_Format = Ant::RHI::Format::D24UnormS8Uint;
    commands->BeginTextureRenderPass(pass);
    commands->EndTextureRenderPass();
    commands->End();
    color.Reset();
    auto& queue = device->GetGraphicsQueue();
    REQUIRE(queue.Execute(*commands) > 0);
    queue.WaitForIdle();
    CHECK(device->CheckValidationErrors());
}

TEST_CASE("D3D12 device teardown tolerates device removal", "[RHI][D3D12][Lifetime]")
{
    Ant::RHI::DeviceDesc desc;
    desc.m_bEnableDebugLayer = false;

    Ant::UniquePtr<Ant::RHI::IRHIDevice> deviceBase =
        Ant::D3D12::CreateD3D12Device(desc);
    auto* device = dynamic_cast<Ant::D3D12::D3D12Device*>(deviceBase.get());
    REQUIRE(device != nullptr);

    ID3D12Device5* removableDevice = nullptr;
    REQUIRE(SUCCEEDED(
        device->GetNativeDevice()->QueryInterface(IID_PPV_ARGS(&removableDevice))));
    removableDevice->RemoveDevice();
    removableDevice->Release();

    CHECK(FAILED(device->GetNativeDevice()->GetDeviceRemovedReason()));
    CHECK_NOTHROW(deviceBase.Reset());
}

TEST_CASE("D3D12 static draw buffers allocate default heap resources", "[RHI][D3D12][Buffer]")
{
    Ant::RHI::DeviceDesc desc;
    desc.m_bEnableDebugLayer = false;
    desc.m_bEnableGpuValidation = false;

    Ant::UniquePtr<Ant::RHI::IRHIDevice> device = Ant::D3D12::CreateD3D12Device(desc);
    const float vertices[] = {
        -1.0f, -1.0f, 0.0f,
        1.0f, -1.0f, 0.0f,
        0.0f, 1.0f, 0.0f,
    };
    const std::uint32_t indices[] = {0u, 1u, 2u};
    const float uniformData[] = {1.0f, 0.0f, 0.0f, 1.0f};
    const Ant::RHI::BufferInitialData vertexInitialData{
        .m_Data = vertices,
        .m_SizeInBytes = sizeof(vertices),
    };
    const Ant::RHI::BufferInitialData indexInitialData{
        .m_Data = indices,
        .m_SizeInBytes = sizeof(indices),
    };
    const Ant::RHI::BufferInitialData uniformInitialData{
        .m_Data = uniformData,
        .m_SizeInBytes = sizeof(uniformData),
    };

    Ant::UniquePtr<Ant::RHI::IRHIBuffer> vertexBuffer = device->CreateBuffer(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = sizeof(vertices),
            .m_Usage = Ant::RHI::BufferUsage::Vertex,
            .m_DebugName = "DefaultHeap.Vertices",
        },
        &vertexInitialData);
    Ant::UniquePtr<Ant::RHI::IRHIBuffer> indexBuffer = device->CreateBuffer(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = sizeof(indices),
            .m_Usage = Ant::RHI::BufferUsage::Index,
            .m_DebugName = "DefaultHeap.Indices",
        },
        &indexInitialData);
    Ant::UniquePtr<Ant::RHI::IRHIBuffer> uniformBuffer = device->CreateBuffer(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = sizeof(uniformData),
            .m_Usage = Ant::RHI::BufferUsage::Uniform,
            .m_DebugName = "UploadHeap.Uniform",
        },
        &uniformInitialData);

    auto* d3d12VertexBuffer = dynamic_cast<Ant::D3D12::D3D12Buffer*>(vertexBuffer.get());
    auto* d3d12IndexBuffer = dynamic_cast<Ant::D3D12::D3D12Buffer*>(indexBuffer.get());
    auto* d3d12UniformBuffer = dynamic_cast<Ant::D3D12::D3D12Buffer*>(uniformBuffer.get());
    REQUIRE(d3d12VertexBuffer != nullptr);
    REQUIRE(d3d12IndexBuffer != nullptr);
    REQUIRE(d3d12UniformBuffer != nullptr);

    D3D12_HEAP_PROPERTIES vertexHeap{};
    D3D12_HEAP_FLAGS vertexHeapFlags{};
    D3D12_HEAP_PROPERTIES indexHeap{};
    D3D12_HEAP_FLAGS indexHeapFlags{};
    D3D12_HEAP_PROPERTIES uniformHeap{};
    D3D12_HEAP_FLAGS uniformHeapFlags{};
    REQUIRE(SUCCEEDED(d3d12VertexBuffer->GetNativeResource()->GetHeapProperties(
        &vertexHeap,
        &vertexHeapFlags)));
    REQUIRE(SUCCEEDED(d3d12IndexBuffer->GetNativeResource()->GetHeapProperties(
        &indexHeap,
        &indexHeapFlags)));
    REQUIRE(SUCCEEDED(d3d12UniformBuffer->GetNativeResource()->GetHeapProperties(
        &uniformHeap,
        &uniformHeapFlags)));

    CHECK(vertexHeap.Type == D3D12_HEAP_TYPE_DEFAULT);
    CHECK(indexHeap.Type == D3D12_HEAP_TYPE_DEFAULT);
    CHECK(uniformHeap.Type == D3D12_HEAP_TYPE_UPLOAD);
}

TEST_CASE("D3D12 material and light path produces deterministic readback pixels", "[RHI][D3D12][Material][Pixel]")
{
    Ant::RHI::DeviceDesc desc;
    desc.m_bEnableDebugLayer = false;
    desc.m_bEnableGpuValidation = false;

    Ant::UniquePtr<Ant::RHI::IRHIDevice> device = Ant::D3D12::CreateD3D12Device(desc);
    Ant::UniquePtr<Ant::RHI::IRHITexture> renderTarget = device->CreateTexture(
        Ant::RHI::TextureDesc{
            .m_Width = 16,
            .m_Height = 16,
            .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
            .m_Usage = Ant::RHI::TextureUsage::RenderTarget | Ant::RHI::TextureUsage::ShaderResource,
            .m_ClearColor = Ant::RHI::ClearColor(0.0f, 0.0f, 0.0f, 1.0f),
            .m_DebugName = "PixelGate.Target",
        });

    const std::array<std::uint8_t, 4> greenPixel = {0u, 255u, 0u, 255u};
    const Ant::RHI::TextureInitialData albedoInitialData{
        .m_Data = greenPixel.data(),
        .m_SizeInBytes = greenPixel.size(),
        .m_RowPitchInBytes = 4,
    };
    Ant::UniquePtr<Ant::RHI::IRHITexture> albedoTexture = device->CreateTexture(
        Ant::RHI::TextureDesc{
            .m_Width = 1,
            .m_Height = 1,
            .m_Format = Ant::RHI::Format::R8G8B8A8Unorm,
            .m_Usage = Ant::RHI::TextureUsage::ShaderResource,
            .m_DebugName = "PixelGate.GreenAlbedo",
        },
        &albedoInitialData);
    Ant::UniquePtr<Ant::RHI::IRHISampler> sampler =
        device->CreateSampler(Ant::RHI::SamplerDesc{
            .m_DebugName = "PixelGate.LinearWrap",
        });

    struct PixelGateVertex
    {
        float m_Position[3];
        float m_UV[2];
        float m_Normal[3];
    };
    const PixelGateVertex vertices[] = {
        PixelGateVertex{{-1.0f, -1.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, 0.0f, 1.0f}},
        PixelGateVertex{{-1.0f, 3.0f, 0.0f}, {0.0f, -1.0f}, {0.0f, 0.0f, 1.0f}},
        PixelGateVertex{{3.0f, -1.0f, 0.0f}, {2.0f, 1.0f}, {0.0f, 0.0f, 1.0f}},
    };
    const std::uint32_t indices[] = {0u, 1u, 2u};
    const Ant::RHI::BufferInitialData vertexInitialData{
        .m_Data = vertices,
        .m_SizeInBytes = sizeof(vertices),
    };
    const Ant::RHI::BufferInitialData indexInitialData{
        .m_Data = indices,
        .m_SizeInBytes = sizeof(indices),
    };
    Ant::UniquePtr<Ant::RHI::IRHIBuffer> vertexBuffer = device->CreateBuffer(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = sizeof(vertices),
            .m_Usage = Ant::RHI::BufferUsage::Vertex,
            .m_DebugName = "PixelGate.Vertices",
        },
        &vertexInitialData);
    Ant::UniquePtr<Ant::RHI::IRHIBuffer> indexBuffer = device->CreateBuffer(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = sizeof(indices),
            .m_Usage = Ant::RHI::BufferUsage::Index,
            .m_DebugName = "PixelGate.Indices",
        },
        &indexInitialData);

    Ant::RHI::MeshUniformData uniformData;
    uniformData.m_Primitive.m_MaterialBaseColor[0] = 1.0f;
    uniformData.m_Primitive.m_MaterialBaseColor[1] = 1.0f;
    uniformData.m_Primitive.m_MaterialBaseColor[2] = 1.0f;
    uniformData.m_Primitive.m_MaterialBaseColor[3] = 1.0f;
    uniformData.m_ForwardLight.m_DirectionAndEnabled[0] = 0.0f;
    uniformData.m_ForwardLight.m_DirectionAndEnabled[1] = 0.0f;
    uniformData.m_ForwardLight.m_DirectionAndEnabled[2] = 1.0f;
    uniformData.m_ForwardLight.m_DirectionAndEnabled[3] = 1.0f;
    uniformData.m_ForwardLight.m_ColorAndIntensity[0] = 1.0f;
    uniformData.m_ForwardLight.m_ColorAndIntensity[1] = 1.0f;
    uniformData.m_ForwardLight.m_ColorAndIntensity[2] = 1.0f;
    uniformData.m_ForwardLight.m_ColorAndIntensity[3] = 0.5f;

    Ant::UniquePtr<Ant::RHI::IRHICommandList> commandList = device->CreateCommandList();
    commandList->Begin();
    commandList->BeginTextureRenderPass(Ant::RHI::TextureRenderPassDesc{
        .m_ColorTarget = renderTarget.get(),
        .m_ColorClear = Ant::RHI::ClearColor(0.0f, 0.0f, 0.0f, 1.0f),
    });
    commandList->SetMeshUniformData(uniformData);
    commandList->SetMaterialBinding(Ant::RHI::MaterialBinding{
        .m_BaseColor = Ant::RHI::SampledTextureBinding{
            .m_View = albedoTexture->GetDefaultShaderResourceView(),
            .m_Sampler = sampler.get(),
        },
        .m_Flags = Ant::RHI::MaterialBindingFlags::HasAlbedoTexture,
    });
    commandList->DrawMesh(Ant::RHI::DrawMeshDesc{
        .m_VertexBuffer = vertexBuffer.get(),
        .m_IndexBuffer = indexBuffer.get(),
        .m_VertexStrideInBytes = sizeof(PixelGateVertex),
        .m_VertexCount = 3,
        .m_IndexFormat = Ant::RHI::IndexFormat::Uint32,
        .m_IndexCount = 3,
    });
    commandList->EndTextureRenderPass();
    commandList->End();
    device->GetGraphicsQueue().Execute(*commandList);
    device->GetGraphicsQueue().WaitForIdle();

    auto* d3d12RenderTarget = dynamic_cast<Ant::D3D12::D3D12Texture*>(renderTarget.get());
    REQUIRE(d3d12RenderTarget != nullptr);
    const Ant::D3D12::D3D12TextureReadback readback = d3d12RenderTarget->ReadbackPixels();
    REQUIRE(readback.m_RowPitchInBytes >= 16u * 4u);
    REQUIRE(readback.m_Pixels.size() >=
        static_cast<std::size_t>(readback.m_RowPitchInBytes) * 16u);

    const std::size_t centerOffset =
        (8u * static_cast<std::size_t>(readback.m_RowPitchInBytes)) + (8u * 4u);
    const std::uint8_t blue = readback.m_Pixels[centerOffset + 0u];
    const std::uint8_t green = readback.m_Pixels[centerOffset + 1u];
    const std::uint8_t red = readback.m_Pixels[centerOffset + 2u];
    const std::uint8_t alpha = readback.m_Pixels[centerOffset + 3u];

    CHECK(blue <= 8u);
    // White directional light at strength 0.5 produces about 0.154 linear
    // green radiance from the diffuse plus GGX terms at the sampled pixel.
    CHECK(green >= 98u);
    CHECK(green <= 106u);
    CHECK(red <= 8u);
    CHECK(alpha >= 250u);
}

TEST_CASE("D3D12 material texture slots accept point filtering and require shared sampler settings", "[RHI][D3D12][Material]")
{
    Ant::RHI::DeviceDesc desc;
    desc.m_bEnableDebugLayer = false;
    desc.m_bEnableGpuValidation = false;

    Ant::UniquePtr<Ant::RHI::IRHIDevice> device = Ant::D3D12::CreateD3D12Device(desc);
    Ant::UniquePtr<Ant::RHI::IRHICommandList> commandList = device->CreateCommandList();
    Ant::UniquePtr<Ant::RHI::IRHITexture> renderTarget = device->CreateTexture(
        Ant::RHI::TextureDesc{
            .m_Width = 16,
            .m_Height = 16,
            .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
            .m_Usage = Ant::RHI::TextureUsage::RenderTarget,
            .m_DebugName = "SamplerContract.Target",
        });
    Ant::UniquePtr<Ant::RHI::IRHITexture> sampledTexture = device->CreateTexture(
        Ant::RHI::TextureDesc{
            .m_Width = 2,
            .m_Height = 2,
            .m_Format = Ant::RHI::Format::R8G8B8A8Unorm,
            .m_Usage = Ant::RHI::TextureUsage::ShaderResource,
            .m_DebugName = "SamplerContract.Albedo",
        });
    Ant::UniquePtr<Ant::RHI::IRHISampler> defaultSampler =
        device->CreateSampler(Ant::RHI::SamplerDesc{
            .m_DebugName = "SamplerContract.LinearWrap",
        });
    Ant::UniquePtr<Ant::RHI::IRHISampler> pointSampler =
        device->CreateSampler(Ant::RHI::SamplerDesc{
            .m_Filter = Ant::RHI::SamplerFilter::Point,
            .m_DebugName = "SamplerContract.PointWrap",
        });
    REQUIRE(sampledTexture->GetDefaultShaderResourceView() != nullptr);

    commandList->Begin();
    commandList->BeginTextureRenderPass(Ant::RHI::TextureRenderPassDesc{
        .m_ColorTarget = renderTarget.get(),
    });

    CHECK_NOTHROW(commandList->SetMaterialBinding(Ant::RHI::MaterialBinding{
        .m_BaseColor = Ant::RHI::SampledTextureBinding{
            .m_View = sampledTexture->GetDefaultShaderResourceView(),
            .m_Sampler = defaultSampler.get(),
        },
        .m_Flags = Ant::RHI::MaterialBindingFlags::HasAlbedoTexture,
    }));
    const Ant::RHI::SampledTextureBinding point{
        sampledTexture->GetDefaultShaderResourceView(), pointSampler.get()};
    const Ant::RHI::SampledTextureBinding linear{
        sampledTexture->GetDefaultShaderResourceView(), defaultSampler.get()};
    CHECK_NOTHROW(commandList->SetMaterialBinding(Ant::RHI::MaterialBinding{
        .m_BaseColor = point,
        .m_Flags = Ant::RHI::MaterialBindingFlags::HasAlbedoTexture,
    }));
    CHECK_THROWS_AS(commandList->SetMaterialBinding(Ant::RHI::MaterialBinding{
        .m_BaseColor = point,
        .m_Normal = linear,
        .m_Flags = Ant::RHI::MaterialBindingFlags::HasAlbedoTexture |
            Ant::RHI::MaterialBindingFlags::HasNormalTexture,
    }), std::runtime_error);
    CHECK_NOTHROW(commandList->SetMaterialBinding(Ant::RHI::MaterialBinding{
        .m_BaseColor = point,
        .m_Normal = point,
        .m_Flags = Ant::RHI::MaterialBindingFlags::HasAlbedoTexture |
            Ant::RHI::MaterialBindingFlags::HasNormalTexture,
    }));

    commandList->EndTextureRenderPass();
    commandList->End();
    device->GetGraphicsQueue().Execute(*commandList);
    device->GetGraphicsQueue().WaitForIdle();
}

TEST_CASE("D3D12 native resource release waits for its fence and drains on idle",
    "[RHI][D3D12][Lifetime][Validation]")
{
    using namespace Ant::RHI;
    using namespace Ant::D3D12;
    auto device = CreateD3D12Device({.m_bRequireValidation = true});
    auto& native = dynamic_cast<D3D12Device&>(*device);
    auto& queue = dynamic_cast<D3D12CommandQueue&>(device->GetGraphicsQueue());
    device->GetGraphicsQueue().WaitForIdle();
    constexpr std::uint32_t resources = 64;
    auto commands = device->CreateCommandList();
    for (unsigned repeat = 0; repeat < 3; ++repeat)
    {
        std::vector<Ant::UniquePtr<IRHIBuffer>> buffers;
        for (unsigned i = 0; i < resources; ++i)
            buffers.push_back(device->CreateBuffer({4096, BufferUsage::Storage, "RHI.ReleaseGate"}));
        struct Gate
        {
            ComPtr<ID3D12Fence> m_Fence;
            ~Gate() { if (m_Fence) (void)m_Fence->Signal(1); }
        } gate;
        REQUIRE(SUCCEEDED(native.GetNativeDevice()->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate.m_Fence))));
        const auto before = queue.GetResourceReleaseStats();
        commands->Begin();
        commands->End();
        REQUIRE(SUCCEEDED(queue.GetNativeQueue()->Wait(gate.m_Fence.Get(), 1)));
        const auto fence = queue.Execute(*commands);
        REQUIRE(queue.GetCompletedFenceValue() < fence);
        buffers.clear();
        queue.RetireCompletedResources();
        CHECK(queue.GetPendingDeletionCount() == resources);
        CHECK(queue.GetResourceReleaseStats().m_Dispatched == before.m_Dispatched);
        CHECK(queue.GetResourceReleaseStats().m_Inline == before.m_Inline);

        REQUIRE(SUCCEEDED(gate.m_Fence->Signal(1)));
        queue.WaitForIdle();
        const auto after = queue.GetResourceReleaseStats();
        CHECK(after.m_Dispatched == after.m_Completed);
        CHECK(after.m_Completed + after.m_Inline == before.m_Completed + before.m_Inline + resources);
        CHECK(after.m_PeakBatch >= resources);
        CHECK(queue.GetPendingDeletionCount() == 0);
    }
    CHECK(device->CheckValidationErrors());
}
