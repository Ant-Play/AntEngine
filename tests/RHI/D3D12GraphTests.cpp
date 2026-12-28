#include "D3D12Buffer.h"
#include "D3D12CommandQueue.h"
#include "D3D12Device.h"
#include "D3D12FrameDescriptors.h"
#include "D3D12RHI.h"
#include "RenderGraphBuilder.h"

#include <catch_amalgamated.hpp>

#include <array>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace
{
    class QueueGate final
    {
    public:
        QueueGate(ID3D12Device& device, ID3D12CommandQueue& queue)
        {
            Ant::D3D12::ThrowIfFailed(device.CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_Fence)),
                                    "Create test queue gate");
            Ant::D3D12::ThrowIfFailed(queue.Wait(m_Fence.Get(), 1), "Gate D3D12 test submissions");
        }

        ~QueueGate() { Release(); }

        void Release() noexcept
        {
            (void)m_Fence->Signal(1);
        }

    private:
        Ant::D3D12::ComPtr<ID3D12Fence> m_Fence;
    };
}

TEST_CASE("D3D12 frame descriptor allocation rolls over, bounds and reuses pages", "[RHI][D3D12][RenderGraph]")
{
    auto rhi = Ant::D3D12::CreateD3D12Device(Ant::RHI::DeviceDesc{.m_bEnableDebugLayer = false});
    auto* device = dynamic_cast<Ant::D3D12::D3D12Device*>(rhi.Get());
    REQUIRE(device != nullptr);
    auto* native = device->GetNativeDevice();
    Ant::D3D12::D3D12FrameDescriptors descriptors(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 4, 2);
    descriptors.ReservePages(native, 1);
    CHECK(descriptors.GetPageCount() == 1u);
    CHECK(descriptors.GetUsedCount() == 0u);
    CHECK_THROWS_AS(descriptors.ReservePages(native, 3), std::invalid_argument);
    const auto first = descriptors.Allocate(native, 3);
    const auto second = descriptors.Allocate(native, 4);
    CHECK(first.m_Heap != second.m_Heap);
    CHECK(descriptors.GetPageCount() == 2u);
    CHECK_THROWS_AS(descriptors.Allocate(native, 0), std::invalid_argument);
    CHECK_THROWS_AS(descriptors.Allocate(native, 5), std::invalid_argument);
    CHECK_THROWS_AS(descriptors.Allocate(native, 1), std::overflow_error);
    descriptors.Reset();
    CHECK(descriptors.Allocate(native, 4).m_Gpu.ptr == first.m_Gpu.ptr);
    CHECK(descriptors.Allocate(native, 4).m_Gpu.ptr == second.m_Gpu.ptr);
}

TEST_CASE("D3D12 queued uploads survive delayed fences and producer destruction", "[RHI][D3D12][RenderGraph]")
{
    using namespace Ant::RHI;
    using namespace Ant::D3D12;
    auto rhi = CreateD3D12Device(DeviceDesc{.m_bEnableDebugLayer = false});
    auto* device = dynamic_cast<D3D12Device*>(rhi.Get());
    REQUIRE(device != nullptr);
    auto& queue = dynamic_cast<D3D12CommandQueue&>(device->GetGraphicsQueue());
    QueueGate gate(*device->GetNativeDevice(), *queue.GetNativeQueue());

    std::vector<std::uint8_t> bytes(D3D12UploadPages::DefaultPageBytes / 2 + 1, 0x47);
    const BufferDesc desc{.m_SizeInBytes = bytes.size(), .m_Usage = BufferUsage::Vertex};
    const BufferInitialData initial{bytes.data(), bytes.size()};
    auto first = device->CreateBuffer(desc, &initial);
    auto second = device->CreateBuffer(desc, &initial);
    REQUIRE(first != nullptr);
    REQUIRE(second != nullptr);
    CHECK(queue.GetUploadPageCount() == 2u);
    CHECK(first->GetUploadDependency().m_Queue == &queue);
    CHECK(first->GetUploadDependency().m_FenceValue < second->GetUploadDependency().m_FenceValue);
    CHECK(queue.GetCompletedFenceValue() < first->GetUploadDependency().m_FenceValue);
    first.reset();
    second.reset();
    gate.Release();
    queue.WaitForIdle();
    auto third = device->CreateBuffer(desc, &initial);
    REQUIRE(third != nullptr);
    CHECK(queue.GetUploadPageCount() == 2u);
    queue.WaitForIdle();
}

TEST_CASE("D3D12 initializes a buffer from separate byte ranges", "[RHI][D3D12][RenderGraph]")
{
    using namespace Ant::RHI;
    auto device = Ant::D3D12::CreateD3D12Device(DeviceDesc{.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    REQUIRE(device);
    const std::array<std::uint8_t, 8> expected{11, 23, 38, 42, 51, 65, 73, 84};
    Ant::UniquePtr<IRHIBuffer> source;
    {
        const std::array<std::uint8_t, 3> prefix{11, 23, 38};
        const std::array<std::uint8_t, 5> suffix{42, 51, 65, 73, 84};
        const std::array<std::span<const std::byte>, 3> parts{
            std::as_bytes(std::span(prefix)), {}, std::as_bytes(std::span(suffix))};
        const BufferInitialData initial{.m_SizeInBytes = expected.size(), .m_Parts = parts};
        source = device->CreateBuffer({expected.size(), BufferUsage::Storage, "Split initial buffer"}, &initial);
    }
    REQUIRE(source);
    auto host = device->CreateBuffer({expected.size(), BufferUsage::HostRead, "Split initial buffer readback"});
    auto commands = device->CreateCommandList();
    commands->Begin();
    commands->Transition({source.Get(), source->GetCurrentAccess(), ResourceAccess::CopySource});
    commands->CopyBuffer(*source, 0, *host, 0, expected.size());
    commands->End();
    const auto fence = device->GetGraphicsQueue().Execute(*commands);
    device->GetGraphicsQueue().WaitForIdle();
    std::array<std::uint8_t, expected.size()> actual{};
    REQUIRE(host->ReadBytes(fence, 0, std::as_writable_bytes(std::span(actual))));
    CHECK(actual == expected);
    CHECK(device->CheckValidationErrors());
}

TEST_CASE("D3D12 initial buffers can span the upload pool page limit", "[RHI][D3D12][LargeBuffer]")
{
    using namespace Ant::RHI;
    using Ant::D3D12::D3D12UploadPages;
    auto device = Ant::D3D12::CreateD3D12Device({.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    REQUIRE(device);
    // Offset the source-part boundaries from the staging-page boundaries.
    std::vector<std::uint8_t> part(D3D12UploadPages::DefaultPageBytes - 68);
    for (std::size_t i = 0; i < part.size(); ++i)
        part[i] = static_cast<std::uint8_t>((i * 13 + i / 251) & 255);
    const auto span = std::as_bytes(std::span(part));
    const auto total = D3D12UploadPages::MaxPageBytes + 128;
    std::vector<std::span<const std::byte>> parts;
    for (std::uint64_t left = total; left;)
    {
        auto current = span.first(static_cast<std::size_t>(std::min<std::uint64_t>(left, span.size())));
        parts.emplace_back();
        parts.push_back(current);
        left -= current.size();
    }
    const BufferInitialData initial{.m_SizeInBytes = total, .m_Parts = parts};
    auto mesh = device->CreateBuffer({total, BufferUsage::Vertex, "Wide mesh buffer"}, &initial);
    REQUIRE(mesh);
    const std::array<std::uint64_t, 5> offsets{0, part.size()-4, D3D12UploadPages::DefaultPageBytes-4,
                                               D3D12UploadPages::MaxPageBytes-4, total-8};
    std::array<std::uint8_t, offsets.size() * 8> actual{}, expected{};
    auto output = device->CreateBuffer({actual.size(), BufferUsage::HostRead, "Wide mesh boundary samples"});
    auto commands = device->CreateCommandList();
    commands->Begin();
    commands->Transition({mesh.Get(), mesh->GetCurrentAccess(), ResourceAccess::CopySource});
    for (std::size_t i = 0; i < offsets.size(); ++i)
    {
        commands->CopyBuffer(*mesh, offsets[i], *output, i * 8, 8);
        for (std::size_t j = 0; j < 8; ++j)
            expected[i*8+j] = part[(offsets[i]+j) % part.size()];
    }
    commands->End();
    const auto fence = device->GetGraphicsQueue().Execute(*commands);
    device->GetGraphicsQueue().WaitForIdle();
    REQUIRE(output->ReadBytes(fence, 0, std::as_writable_bytes(std::span(actual))));
    CHECK(actual == expected);
    CHECK(device->CheckValidationErrors().HasValue());
}

TEST_CASE("D3D12 graph records transient shadow depth and consumes pending uploads explicitly",
    "[RHI][D3D12][RenderGraph][Shadow][Validation]")
{
    using namespace Ant::RHI;
    using namespace Ant::Render;
    using namespace Ant::D3D12;
    auto rhi = CreateD3D12Device(DeviceDesc{.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    auto* device = dynamic_cast<D3D12Device*>(rhi.Get());
    REQUIRE(device != nullptr);
    REQUIRE(device->IsValidationAvailable());
    auto commands = device->CreateCommandList();
    auto& queue = dynamic_cast<D3D12CommandQueue&>(device->GetGraphicsQueue());
    QueueGate gate(*device->GetNativeDevice(), *queue.GetNativeQueue());

    const std::array<float, 9> triangle{-0.75f, -0.75f, 0.25f, 0.0f, 0.75f, 0.25f, 0.75f, -0.75f, 0.25f};
    const std::array<std::uint32_t, 3> indexData{0, 1, 2};
    const BufferInitialData vertexData{triangle.data(), sizeof(triangle)};
    const BufferInitialData initialIndices{indexData.data(), sizeof(indexData)};
    auto vertices = device->CreateBuffer(BufferDesc{
        .m_SizeInBytes = sizeof(triangle), .m_Usage = BufferUsage::Vertex}, &vertexData);
    auto indices = device->CreateBuffer(BufferDesc{
        .m_SizeInBytes = sizeof(indexData), .m_Usage = BufferUsage::Index}, &initialIndices);
    auto color = device->CreateTexture(TextureDesc{.m_Width = 8, .m_Height = 8,
        .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource});
    REQUIRE(vertices != nullptr);
    REQUIRE(indices != nullptr);
    REQUIRE(color != nullptr);
    RenderGraphBuilder graph("D3D12TransientShadow");
    const auto depth = graph.CreateTexture(TextureDesc{
        .m_Width = 8, .m_Height = 8, .m_Format = Format::D32Float,
        .m_Usage = TextureUsage::DepthStencil | TextureUsage::ShaderResource});
    const auto target = graph.ImportTexture({.m_Texture = color.Get(), .m_FinalAccess = ResourceAccess::ShaderResource});
    const auto vertex = graph.ImportBuffer({.m_Buffer = vertices.Get()});
    const auto index = graph.ImportBuffer({
        .m_Buffer = indices.Get(), .m_UploadDependency = indices->GetUploadDependency()});
    graph.AddRasterPass({
        .m_Name = "DepthOnly", .m_DepthTarget = depth, .m_ReadBuffers = {vertex, index}},
        [&](RenderGraphRasterEncoder& encoder)
        {
            encoder.SetGraphicsPipeline(GraphicsPipeline::DepthOnly);
            encoder.SetMeshUniformData({});
            encoder.BindVertexBuffer(*vertices, 12, 3);
            encoder.BindIndexBuffer(*indices, IndexFormat::Uint32);
            encoder.DrawIndexed(3);
        });
    graph.AddRasterPass({.m_Name = "Lighting", .m_ColorTarget = target, .m_ReadTextures = {depth}},
                        [&](RenderGraphRasterEncoder& encoder) { encoder.SetShadowMap(depth); });

    commands->Begin();
    CHECK_THROWS_WITH(graph.Execute(*device, *commands),
                      Catch::Matchers::ContainsSubstring("explicit pending upload dependency"));
    CHECK(graph.ImportBuffer({
        .m_Buffer = vertices.Get(), .m_UploadDependency = vertices->GetUploadDependency()}) == vertex);
    graph.Execute(*device, *commands);
    commands->End();
    CHECK(color->GetCurrentAccess() == ResourceAccess::ShaderResource);
    vertices.reset();
    indices.reset();
    color.reset();
    REQUIRE(queue.Execute(*commands) > 0u);
    gate.Release();
    queue.WaitForIdle();
    const auto validation = device->CheckValidationErrors();
    INFO(validation.GetError());
    CHECK(validation);
}

TEST_CASE("D3D12 graph compute dispatch writes bounded range and orders UAV hazards",
    "[RHI][D3D12][RenderGraph][Compute][Validation]")
{
    using namespace Ant::RHI;
    using namespace Ant::Render;
    using namespace Ant::D3D12;
    auto rhi = CreateD3D12Device(DeviceDesc{.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    auto* device = dynamic_cast<D3D12Device*>(rhi.Get());
    REQUIRE(device != nullptr);
    REQUIRE(device->IsValidationAvailable());
    auto commands = device->CreateCommandList();
    auto& nativeCommands = dynamic_cast<D3D12CommandList&>(*commands);
    auto& queue = device->GetGraphicsQueue();
    constexpr std::uint32_t elements = 130;
    constexpr auto bytes = elements * sizeof(std::uint32_t);
    auto destination = device->CreateBuffer(BufferDesc{.m_SizeInBytes = bytes, .m_Usage = BufferUsage::Copy});
    REQUIRE(destination != nullptr);
    auto& nativeDestination = dynamic_cast<D3D12Buffer&>(*destination);

    D3D12_HEAP_PROPERTIES heap{};
    heap.Type = D3D12_HEAP_TYPE_READBACK;
    heap.CreationNodeMask = 1;
    heap.VisibleNodeMask = 1;
    const auto resourceDesc = nativeDestination.GetNativeResource()->GetDesc();
    ComPtr<ID3D12Resource> readback;
    REQUIRE(SUCCEEDED(device->GetNativeDevice()->CreateCommittedResource(
        &heap, D3D12_HEAP_FLAG_NONE, &resourceDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
        IID_PPV_ARGS(&readback))));

    RenderGraphBuilder graph("ComputeReadback");
    const auto storage = graph.CreateBuffer(BufferDesc{.m_SizeInBytes = bytes, .m_Usage = BufferUsage::Storage});
    const auto output = graph.ImportBuffer({
        .m_Buffer = destination.Get(), .m_FinalAccess = ResourceAccess::CopySource});
    graph.AddComputePass({.m_Name = "Initialize", .m_WriteBuffers = {storage}}, [&](auto& encoder)
    {
        encoder.SetComputePipeline(ComputePipeline::FillUint32);
        encoder.BindStorageBuffer(0, storage);
        encoder.SetConstants(FillUint32Constants{0x12345678, 0, elements, 0});
        CHECK_THROWS_AS(encoder.Dispatch(2), std::invalid_argument);
        encoder.Dispatch(3);
    });
    graph.AddComputePass({.m_Name = "Override", .m_WriteBuffers = {storage}}, [&](auto& encoder)
    {
        encoder.SetComputePipeline(ComputePipeline::FillUint32);
        encoder.BindStorageBuffer(0, storage);
        encoder.SetConstants(FillUint32Constants{0x10203040, 5, 65, 0});
        encoder.Dispatch(2);
        encoder.SetConstants(FillUint32Constants{0x789AbCdE, 7, 1, 0});
        encoder.Dispatch(1);
    });
    graph.AddBufferCopyPass({
        .m_Name = "Read", .m_Source = storage, .m_Destination = output, .m_SizeInBytes = bytes});

    commands->Begin();
    graph.Execute(*device, *commands);
    nativeCommands.GetNativeCommandList()->CopyBufferRegion(
        readback.Get(), 0, nativeDestination.GetNativeResource(), 0, bytes);
    commands->End();
    REQUIRE(queue.Execute(*commands) > 0u);
    queue.WaitForIdle();
    const auto validation = device->CheckValidationErrors();
    INFO(validation.GetError());
    CHECK(validation);

    void* mapped = nullptr;
    const D3D12_RANGE readRange{0u, bytes};
    REQUIRE(SUCCEEDED(readback->Map(0, &readRange, &mapped)));
    const auto* values = static_cast<const std::uint32_t*>(mapped);
    for (std::uint32_t index = 0; index < elements; ++index)
    {
        const std::uint32_t expected = index == 7 ? 0x789AbCdEu :
            (index >= 5 && index < 70 ? 0x10203040u : 0x12345678u);
        CHECK(values[index] == expected);
    }
    const D3D12_RANGE writtenRange{0, 0};
    readback->Unmap(0, &writtenRange);
}

TEST_CASE("D3D12 queue retires submitted attachments without reusing their frame context",
    "[RHI][D3D12][RenderGraph][Lifetime][Validation]")
{
    using namespace Ant::RHI;
    using namespace Ant::D3D12;
    auto rhi = CreateD3D12Device(DeviceDesc{.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    auto* device = dynamic_cast<D3D12Device*>(rhi.Get());
    REQUIRE(device != nullptr);
    auto commands = device->CreateCommandList();
    auto color = device->CreateTexture(TextureDesc{
        .m_Width = 16,
        .m_Height = 16,
        .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource,
        .m_DebugName = "SubmissionRetirement.Color",
    });
    REQUIRE(color != nullptr);
    auto& queue = dynamic_cast<D3D12CommandQueue&>(device->GetGraphicsQueue());
    QueueGate gate(*device->GetNativeDevice(), *queue.GetNativeQueue());

    commands->Begin();
    commands->Transition(ResourceTransitionDesc{
        .m_Resource = color.Get(),
        .m_Before = ResourceAccess::ShaderResource,
        .m_After = ResourceAccess::RenderTarget,
    });
    CHECK(color->GetCurrentAccess() == ResourceAccess::RenderTarget);
    CHECK_THROWS_AS(queue.Execute(*commands), std::runtime_error);
    CHECK(queue.GetPendingSubmissionCount() == 0);
    commands->Abandon();
    CHECK(color->GetCurrentAccess() == ResourceAccess::ShaderResource);
    CHECK(queue.GetPendingSubmissionCount() == 0);

    commands->Begin();
    commands->BeginTextureRenderPass(TextureRenderPassDesc{.m_ColorTarget = color.Get()});
    commands->EndTextureRenderPass();
    commands->End();
    const auto fence = queue.Execute(*commands);
    REQUIRE(fence > 0);
    CHECK(queue.GetCompletedFenceValue() < fence);
    CHECK(queue.GetPendingSubmissionCount() == 1);
    color.Reset();

    gate.Release();
    queue.WaitForIdle();
    CHECK(queue.GetCompletedFenceValue() >= fence);
    CHECK(queue.GetPendingSubmissionCount() == 0);
    const auto validation = device->CheckValidationErrors();
    INFO(validation.GetError());
    CHECK(validation);
}
