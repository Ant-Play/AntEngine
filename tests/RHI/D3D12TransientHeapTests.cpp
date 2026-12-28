#include "D3D12Device.h"
#include "D3D12RHI.h"
#include "ProjectShaderCompiler.h"
#include "RenderGraphBuilder.h"
#include "Serialization/Json.h"
#include "ShaderArtifact.h"

#include <catch_amalgamated.hpp>

#include <array>
#include <chrono>
#include <cstring>
#include <iostream>
#include <optional>

using namespace Ant::RHI;
using namespace Ant::Render;

namespace
{
    using Clock = std::chrono::steady_clock;
    using Ant::Json::Value;

    struct Extent { std::uint32_t m_Width; std::uint32_t m_Height; };

    constexpr std::array Colors{ClearColor{1, 0, 0, 1}, ClearColor{0, 1, 0, 1}, ClearColor{0, 0, 1, 1}};
    constexpr std::array ExpectedPixels{std::array<std::uint8_t, 4>{255, 0, 0, 255},
        std::array<std::uint8_t, 4>{0, 255, 0, 255}, std::array<std::uint8_t, 4>{0, 0, 255, 255}};

    TextureDesc MakeColorDesc(Extent extent, std::string name, ClearColor clear = {})
    {
        return {.m_Width = extent.m_Width, .m_Height = extent.m_Height, .m_Format = Format::R8G8B8A8Unorm,
            .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource, .m_ClearColor = clear,
            .m_DebugName = std::move(name)};
    }

    Ant::UniquePtr<IRHIPipeline> MakePipeline(IRHIDevice& device, Format outputFormat = Format::R8G8B8A8Unorm)
    {
        const auto source = std::filesystem::path(ANT_TRANSIENT_SHADER_FIXTURES) / "TransientHeapDisplay.ash";
        const auto vertex = CompileShaderFile(source, "VSMain", ShaderStage::Vertex);
        const auto pixel = CompileShaderFile(source, "PSMain", ShaderStage::Pixel);
        return device.CreateGraphicsPipeline({.m_VertexShader = {vertex}, .m_PixelShader = {pixel},
            .m_ColorFormat = outputFormat, .m_CullMode = CullMode::None, .m_DebugName = "TransientChannelReadback"});
    }

    std::vector<RenderGraphPlacement> Record(IRHIDevice& device, IRHICommandList& commands, RenderGraphTransientPool& pool,
        const IRHIPipeline& pipeline, Extent extent, IRHITexture* output, IRHISwapChain* swapChain, bool injectFailure = false)
    {
        RenderGraphBuilder graph("TransientComparison", &pool);
        const auto destination = output ? graph.ImportTexture({.m_Texture = output}) : RenderGraphTextureHandle{};
        const auto swapChainTarget = swapChain ? graph.ImportSwapChain({.m_SwapChain = swapChain}) : RenderGraphSwapChainHandle{};
        std::array<RenderGraphTextureHandle, 3> channels;
        for (std::size_t i = 0; i < channels.size(); ++i)
            channels[i] = graph.CreateTexture(MakeColorDesc(extent, "ScratchChannel" + std::to_string(i), Colors[i]));

        const auto write = [&](std::uint32_t index)
        {
            graph.AddRasterPass({.m_Name = "WriteChannel" + std::to_string(index), .m_ColorTarget = channels[index],
                .m_ColorClear = Colors[index]}, [index, injectFailure](RenderGraphRasterEncoder&)
            {
                if (injectFailure && index == 1) throw std::runtime_error("injected alias recording failure");
            });
        };
        const auto display = [&](std::uint32_t index)
        {
            const auto left = extent.m_Width * index / 3;
            const auto right = extent.m_Width * (index + 1) / 3;
            ViewportDesc viewport(static_cast<float>(right - left), static_cast<float>(extent.m_Height));
            viewport.m_X = static_cast<float>(left);
            graph.AddRasterPass({.m_Name = "DisplayChannel" + std::to_string(index), .m_ColorTarget = destination,
                .m_SwapChainTarget = swapChainTarget, .m_ReadTextures = {channels[index]}, .m_Viewport = viewport,
                .m_ColorLoad = index == 0 ? AttachmentLoadOp::Clear : AttachmentLoadOp::Load},
                [channel = channels[index], &pipeline](RenderGraphRasterEncoder& raster)
            {
                const std::array bindings{RenderGraphShaderBinding{.m_Name = "Channel", .m_Texture = channel}};
                raster.DrawProgrammable({.m_Pipeline = &pipeline, .m_Bindings = bindings, .m_VertexCount = 3});
            });
        };
        write(0);
        display(0);
        write(1);
        write(2);
        display(1);
        display(2);
        graph.Execute(device, commands);
        const auto placements = graph.GetTransientPlacements();
        return {placements.begin(), placements.end()};
    }

    void CheckLifetimes(std::span<const RenderGraphPlacement> placements, bool aliases)
    {
        REQUIRE(placements.size() == 3);
        const auto& a = placements[0];
        const auto& b = placements[1];
        const auto& c = placements[2];
        CHECK(a.m_LastUse < b.m_FirstUse);
        CHECK(c.m_FirstUse <= b.m_LastUse);
        CHECK((c.m_Offset >= b.m_Offset + b.m_Bytes || b.m_Offset >= c.m_Offset + c.m_Bytes));
        CHECK(b.m_AliasBefore.has_value() == aliases);
        if (aliases)
        {
            CHECK(b.m_Offset == a.m_Offset);
            CHECK(b.m_AliasBefore == a.m_Resource);
        }
        else
            CHECK(b.m_Offset >= a.m_Offset + a.m_Bytes);
        for (const auto& placement : placements)
        {
            REQUIRE(placement.m_Alignment > 0);
            CHECK(placement.m_Offset % placement.m_Alignment == 0);
        }
    }

    std::uint64_t CheckPixels(const Ant::D3D12::D3D12TextureReadback& image, Extent extent,
        Format format = Format::R8G8B8A8Unorm)
    {
        REQUIRE(image.m_Width == extent.m_Width);
        REQUIRE(image.m_Height == extent.m_Height);
        REQUIRE(image.m_Pixels.size() >= static_cast<std::size_t>(image.m_RowPitchInBytes) * extent.m_Height);
        const auto red = format == Format::B8G8R8A8Unorm ? 2u : 0u;
        const auto blue = 2u - red;
        for (std::uint32_t i = 0; i < 3; ++i)
        {
            const auto x = (2 * i + 1) * extent.m_Width / 6;
            const auto start = extent.m_Height / 2 * image.m_RowPitchInBytes + x * 4;
            const std::array pixel{image.m_Pixels[start + red], image.m_Pixels[start + 1],
                image.m_Pixels[start + blue], image.m_Pixels[start + 3]};
            CHECK(pixel == ExpectedPixels[i]);
        }
        std::vector<std::uint8_t> tight;
        tight.reserve(static_cast<std::size_t>(extent.m_Width) * 4 * extent.m_Height);
        for (std::uint32_t y = 0; y < extent.m_Height; ++y)
        {
            const auto* row = image.m_Pixels.data() + static_cast<std::size_t>(y) * image.m_RowPitchInBytes;
            tight.insert(tight.end(), row, row + static_cast<std::size_t>(extent.m_Width) * 4);
        }
        return HashShaderBytes(tight.data(), tight.size());
    }

    double Percentile(std::vector<double> samples, unsigned percentile)
    {
        REQUIRE_FALSE(samples.empty());
        std::ranges::sort(samples);
        return samples[((samples.size() - 1) * percentile + 99) / 100];
    }

    struct QueueGate
    {
        QueueGate(Ant::D3D12::D3D12Device& device, Ant::D3D12::D3D12CommandQueue& queue)
        {
            Ant::D3D12::ThrowIfFailed(device.GetNativeDevice()->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_Fence)),
                "Create transient fixture fence gate");
            Ant::D3D12::ThrowIfFailed(queue.GetNativeQueue()->Wait(m_Fence.Get(), 1), "Gate transient fixture submissions");
        }
        ~QueueGate() { Release(); }
        void Release() const noexcept { (void)m_Fence->Signal(1); }
        Ant::D3D12::ComPtr<ID3D12Fence> m_Fence;
    };

    class BudgetTestQueue final : public IRHICommandQueue
    {
    public:
        explicit BudgetTestQueue(IRHICommandQueue& queue) : m_Queue(queue) {}

        struct GatedSubmission { const QueueGate* m_Gate = nullptr; std::uint64_t m_Fence = 0; };

        std::uint64_t Execute(IRHICommandList& commands) override { return m_Queue.Execute(commands); }
        std::uint64_t GetCompletedFenceValue() const override { return m_Queue.GetCompletedFenceValue(); }
        bool WaitForSubmittedFence(std::uint64_t fenceValue) override
        {
            m_WaitedFences.push_back(fenceValue);
            // Keep later work blocked so a full queue drain fails the test.
            for (const auto& submission : m_Submissions)
                if (submission.m_Gate && submission.m_Fence <= fenceValue)
                    submission.m_Gate->Release();
            return m_Queue.WaitForSubmittedFence(fenceValue);
        }
        void WaitForIdle() override
        {
            ++m_IdleWaits;
            for (const auto& submission : m_Submissions)
                if (submission.m_Gate) submission.m_Gate->Release();
            m_Queue.WaitForIdle();
        }

        std::array<GatedSubmission, 2> m_Submissions;
        std::vector<std::uint64_t> m_WaitedFences;
        unsigned m_IdleWaits = 0;

    private:
        IRHICommandQueue& m_Queue;
    };

    class BudgetTestDevice final : public IRHIDevice
    {
    public:
        explicit BudgetTestDevice(IRHIDevice& device) : m_Queue(device.GetGraphicsQueue()), m_Device(device) {}

        std::string GetAdapterName() const override { return m_Device.GetAdapterName(); }
        Ant::UniquePtr<IRHISwapChain> CreateSwapChain(const SwapChainDesc& desc) override { return m_Device.CreateSwapChain(desc); }
        Ant::UniquePtr<IRHICommandList> CreateCommandList() override { return m_Device.CreateCommandList(); }
        Ant::UniquePtr<IRHIBuffer> CreateBuffer(const BufferDesc& desc, const BufferInitialData* data) override
        {
            return m_Device.CreateBuffer(desc, data);
        }
        Ant::UniquePtr<IRHITexture> CreateTexture(const TextureDesc& desc, const TextureInitialData* data) override
        {
            return m_Device.CreateTexture(desc, data);
        }
        Ant::UniquePtr<IRHISampler> CreateSampler(const SamplerDesc& desc) override { return m_Device.CreateSampler(desc); }
        std::uint64_t GetAllocationBytes(const TextureDesc& desc) const noexcept override { return m_Device.GetAllocationBytes(desc); }
        IRHICommandQueue& GetGraphicsQueue() override { return m_Queue; }

        BudgetTestQueue m_Queue;

    private:
        IRHIDevice& m_Device;
    };

    struct HiddenWindow
    {
        HiddenWindow()
            // The frame-latency test exercises WS_VISIBLE. Keep its native
            // fixtures outside the full multi-monitor desktop and out of Alt-Tab.
            : m_Handle(CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                L"STATIC", L"Ant D3D12 transient resize fixture", WS_OVERLAPPEDWINDOW,
                GetSystemMetrics(SM_XVIRTUALSCREEN) - 2048, GetSystemMetrics(SM_YVIRTUALSCREEN) - 2048,
                640, 480, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr)) {}
        ~HiddenWindow() { if (m_Handle) DestroyWindow(m_Handle); }
        HWND m_Handle;
    };
}

TEST_CASE("Three-pass-output D3D12 workload compares committed, placed and aliased memory", "[TransientHeap][Benchmark]")
{
    constexpr Extent extent{1024, 768};
    constexpr std::uint32_t frames = 16;
    std::array<std::uint64_t, 3> frameHashes{};
    std::array<std::uint64_t, 3> frameAllocations{};
    constexpr std::array modes{RenderGraphTransientMode::Committed, RenderGraphTransientMode::Placed,
        RenderGraphTransientMode::Aliased};
    constexpr std::array labels{"committed", "placed", "aliased"};
    for (std::size_t mode = 0; mode < modes.size(); ++mode)
    {
        auto device = Ant::D3D12::CreateD3D12Device({.m_bEnableDebugLayer = false});
        auto& queue = device->GetGraphicsQueue();
        REQUIRE(device->GetTransientHeapTier() >= 1);
        auto pipeline = MakePipeline(*device);
        auto output = device->CreateTexture(MakeColorDesc(extent, "BenchmarkOutput"));
        auto commands = device->CreateCommandList();
        RenderGraphTransientPool pool(256ull * 1024 * 1024, 128, modes[mode]);
        const auto baseline = device->QueryVideoMemoryUsage();
        auto peak = baseline.m_LocalBytes;
        std::vector<double> record, waits, gpu;
        Value::Array placementReport;
        for (std::uint32_t i = 0; i < frames; ++i)
        {
            commands->Begin();
            commands->CaptureGpuTiming(i + 1);
            const auto start = Clock::now();
            const auto placements = Record(*device, *commands, pool, *pipeline, extent, output.get(), nullptr);
            commands->End();
            record.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
            waits.push_back(commands->GetRecordingWaitMilliseconds());
            if (i == 0)
            {
                frameAllocations[mode] = pool.GetUsage().m_ReservedBytes;
                if (mode == 0) CHECK(placements.empty());
                else CheckLifetimes(placements, mode == 2);
                for (const auto& placement : placements)
                {
                    placementReport.push_back(Value::FromObject({
                        {"resource", Value::FromUInt64(placement.m_Resource)},
                        {"firstUse", Value::FromUInt64(placement.m_FirstUse)}, {"lastUse", Value::FromUInt64(placement.m_LastUse)},
                        {"offset", Value::FromUInt64(placement.m_Offset)}, {"bytes", Value::FromUInt64(placement.m_Bytes)},
                        {"alignment", Value::FromUInt64(placement.m_Alignment)},
                        {"aliasBefore", placement.m_AliasBefore ? Value::FromUInt64(*placement.m_AliasBefore) : Value::Null()},
                    }));
                }
            }
            queue.Execute(*commands);
            peak = std::max(peak, device->QueryVideoMemoryUsage().m_LocalBytes);
        }
        queue.WaitForIdle();
        for (const auto& timing : commands->TakeCompletedGpuTimings())
        {
            double time = 0;
            for (const auto& range : timing.m_Ranges) time += range.m_Milliseconds;
            gpu.push_back(time);
        }
        REQUIRE(gpu.size() == frames);
        frameHashes[mode] = CheckPixels(Ant::D3D12::ReadbackTexturePixels(*output), extent);
        const auto usage = pool.GetUsage();
        std::cout << "AntTransientBenchmark " << Ant::Json::Write(Value::FromObject({
            {"mode", Value::FromString(labels[mode])}, {"adapter", Value::FromString(device->GetAdapterName())},
            {"heapTier", Value::FromUInt64(usage.m_HeapTier)}, {"frames", Value::FromUInt64(frames)},
            {"width", Value::FromUInt64(extent.m_Width)}, {"height", Value::FromUInt64(extent.m_Height)},
            {"firstFrameBackingBytes", Value::FromUInt64(frameAllocations[mode])},
            {"poolPeakBackingBytes", Value::FromUInt64(usage.m_PeakReservedBytes)},
            {"dxgiLocalAvailable", Value::FromBool(baseline.m_bAvailable)},
            {"dxgiLocalBaselineBytes", Value::FromUInt64(baseline.m_LocalBytes)},
            {"dxgiLocalPeakBytes", Value::FromUInt64(peak)}, {"dxgiBudgetBytes", Value::FromUInt64(baseline.m_LocalBudgetBytes)},
            {"recordP50Ms", Value::FromDouble(Percentile(record, 50))}, {"recordP95Ms", Value::FromDouble(Percentile(record, 95))},
            {"waitP95Ms", Value::FromDouble(Percentile(waits, 95))}, {"gpuPassP95Ms", Value::FromDouble(Percentile(gpu, 95))},
            {"heapAllocations", Value::FromUInt64(usage.m_HeapAllocations)}, {"heapReuses", Value::FromUInt64(usage.m_HeapReuses)},
            {"placedResources", Value::FromUInt64(usage.m_PlacedResources)}, {"aliasBarriers", Value::FromUInt64(usage.m_AliasBarriers)},
            {"pixelHash", Value::FromUInt64(frameHashes[mode])},
            {"firstFramePlacements", Value::FromArray(std::move(placementReport))},
        }), false) << '\n';
    }
    CHECK(frameHashes[0] == frameHashes[1]);
    CHECK(frameHashes[0] == frameHashes[2]);
    CHECK(frameAllocations[2] < frameAllocations[1]);
    CHECK(frameAllocations[2] < frameAllocations[0]);
}

TEST_CASE("Committed render targets recycle after the last graph use and stay leased until submission",
    "[TransientHeap][Lifetime][HdrResize]")
{
    auto device = Ant::D3D12::CreateD3D12Device({.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    auto& queue = device->GetGraphicsQueue();
    constexpr Extent size{384, 216};
    auto pipeline = MakePipeline(*device);
    auto source = device->CreateTexture(MakeColorDesc(size, "Input", Colors[0]));
    auto output = device->CreateTexture(MakeColorDesc(size, "Readback"));
    const auto bytes = device->GetAllocationBytes(MakeColorDesc(size, "Scratch"));
    REQUIRE(bytes > 0);
    RenderGraphTransientPool pool(2 * bytes, 2, RenderGraphTransientMode::Committed,
        RenderGraphTransientBudgetPolicy::WaitForSubmittedWork);
    auto commands = device->CreateCommandList();
    commands->Begin();
    RenderGraphBuilder graph("SerialOptics", &pool);
    auto image = graph.ImportTexture({.m_Texture = source.get()});
    const auto result = graph.ImportTexture({.m_Texture = output.get()});
    graph.AddRasterPass({.m_Name = "Clear", .m_ColorTarget = image, .m_ColorClear = Colors[0]},
        [](RenderGraphRasterEncoder&) {});
    // The intermediate texture is sampled while its successor is written.
    // Adjacent lifetimes overlap, but every other target can share storage.
    for (int i = 0; i < 6; ++i)
    {
        const auto dest = i == 5 ? result : graph.CreateTexture(MakeColorDesc(size, "Optics" + std::to_string(i)));
        graph.AddRasterPass({.m_Name = "Resolve" + std::to_string(i), .m_ColorTarget = dest, .m_ReadTextures = {image}},
            [image, &pipeline](RenderGraphRasterEncoder& encoder) {
                const std::array bindings{RenderGraphShaderBinding{.m_Name = "Channel", .m_Texture = image}};
                encoder.DrawProgrammable({.m_Pipeline = pipeline.get(), .m_Bindings = bindings, .m_VertexCount = 3});
            });
        image = dest;
    }
    REQUIRE_NOTHROW(graph.Execute(*device, *commands));
    commands->End();
    CHECK(pool.GetUsage().m_Allocations == 2);
    CHECK(pool.GetUsage().m_Reuses == 3);
    CHECK(pool.GetUsage().m_PeakReservedBytes == 2 * bytes);
    CHECK(pool.GetUsage().m_BudgetWaits == 0);
    auto other = device->CreateCommandList();
    other->Begin();
    RenderGraphBuilder concurrent("UnsubmittedPeer", &pool);
    const auto scratch = concurrent.CreateTexture(MakeColorDesc(size, "Other"));
    concurrent.AddRasterPass({.m_Name = "Peer", .m_ColorTarget = scratch}, [](RenderGraphRasterEncoder&) {});
    CHECK_THROWS_AS(concurrent.Execute(*device, *other), std::runtime_error);
    other->Abandon();
    queue.Execute(*commands);
    queue.WaitForIdle();
    const auto pixels = Ant::D3D12::ReadbackTexturePixels(*output);
    REQUIRE(pixels.m_Pixels.size() >= pixels.m_RowPitchInBytes * size.m_Height);
    CHECK(std::memcmp(pixels.m_Pixels.data() + pixels.m_RowPitchInBytes * 100 + 120 * 4,
        ExpectedPixels[0].data(), 4) == 0);
    CHECK(device->CheckValidationErrors().HasValue());
}

TEST_CASE("Ordered graphics attachments survive overlapping submissions and an abandoned recording",
    "[TransientHeap][Lifetime][Ordered]")
{
    auto device = Ant::D3D12::CreateD3D12Device({.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    auto& backend = dynamic_cast<Ant::D3D12::D3D12Device&>(*device);
    auto& queue = dynamic_cast<Ant::D3D12::D3D12CommandQueue&>(device->GetGraphicsQueue());
    BudgetTestQueue foreignQueue(queue);
    constexpr Extent size{384, 216};
    auto pipeline = MakePipeline(*device);
    auto first = device->CreateTexture(MakeColorDesc(size, "First"));
    auto second = device->CreateTexture(MakeColorDesc(size, "Second"));
    auto submitted = device->CreateCommandList();
    auto abandoned = device->CreateCommandList();
    auto next = device->CreateCommandList();
    auto peer = device->CreateCommandList();
    RenderGraphTransientPool pool(32ull << 20, 16, RenderGraphTransientMode::Committed,
        RenderGraphTransientBudgetPolicy::OrderedAttachments);
    queue.WaitForIdle();
    {
        // The oversized budget lets a regression allocate another set rather
        // than deadlock on our deliberately held queue fence.
        QueueGate gate(backend, queue);
        submitted->Begin();
        REQUIRE(submitted->SupportsOrderedAttachmentReuse(queue));
        REQUIRE_FALSE(submitted->SupportsOrderedAttachmentReuse(foreignQueue));
        Record(*device, *submitted, pool, *pipeline, size, first.get(), nullptr);
        submitted->End();
        const auto fence = queue.Execute(*submitted);
        CHECK(queue.GetCompletedFenceValue() < fence);
        CHECK(pool.GetUsage().m_Allocations == 3);

        abandoned->Begin();
        Record(*device, *abandoned, pool, *pipeline, size, second.get(), nullptr);
        CHECK(pool.GetUsage().m_OrderedReuses == 3);
        abandoned->Abandon();
        next->Begin();
        Record(*device, *next, pool, *pipeline, size, second.get(), nullptr);
        CHECK(pool.GetUsage().m_OrderedReuses == 6);
        CHECK(pool.GetUsage().m_Allocations == 3);
        // An unsubmitted peer must never steal any of the open list's leases.
        peer->Begin();
        RenderGraphBuilder graph("OrderedPeer", &pool);
        const auto scratch = graph.CreateTexture(MakeColorDesc(size, "Peer", Colors[0]));
        graph.AddRasterPass({.m_Name = "Peer", .m_ColorTarget = scratch, .m_ColorClear = Colors[0]},
            [](RenderGraphRasterEncoder&) {});
        graph.Execute(*device, *peer);
        CHECK(pool.GetUsage().m_Allocations == 4);
        peer->Abandon();
        next->End();
        CHECK(queue.Execute(*next) > fence);
        CHECK(queue.GetCompletedFenceValue() < fence);
        CHECK(pool.GetUsage().m_BudgetWaits == 0);
    }
    queue.WaitForIdle();
    const auto left = CheckPixels(Ant::D3D12::ReadbackTexturePixels(*first), size);
    const auto right = CheckPixels(Ant::D3D12::ReadbackTexturePixels(*second), size);
    CHECK(left == right);
    CHECK(device->CheckValidationErrors().HasValue());
}

TEST_CASE("Placed heap budgets respect GPU fences, recording abandonment and actual swap-chain resize", "[TransientHeap][Lifetime]")
{
    auto device = Ant::D3D12::CreateD3D12Device({.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    auto& backend = dynamic_cast<Ant::D3D12::D3D12Device&>(*device);
    auto& queue = dynamic_cast<Ant::D3D12::D3D12CommandQueue&>(device->GetGraphicsQueue());
    auto pipeline = MakePipeline(*device);
    constexpr Extent initialExtent{384, 256};
    constexpr Extent expandedExtent{768, 512};
    const auto size = device->GetTransientAllocationInfo(MakeColorDesc(expandedExtent, "Expanded")).m_Bytes;
    REQUIRE(size > 0);
    RenderGraphTransientPool pool(size * 2, 1, RenderGraphTransientMode::Aliased);
    auto first = device->CreateCommandList();
    auto next = device->CreateCommandList();
    auto output = device->CreateTexture(MakeColorDesc(expandedExtent, "LifetimeOutput"));
    {
        QueueGate gate(backend, queue);
        first->Begin();
        CheckLifetimes(Record(*device, *first, pool, *pipeline, expandedExtent, output.get(), nullptr), true);
        first->End();
        const auto fence = queue.Execute(*first);
        REQUIRE(queue.GetCompletedFenceValue() < fence);
        next->Begin();
        CHECK_THROWS_WITH(Record(*device, *next, pool, *pipeline, expandedExtent, output.get(), nullptr),
            Catch::Matchers::ContainsSubstring("in-flight resources"));
        next->Abandon();
        CHECK(pool.GetUsage().m_BudgetRejections == 1);
        gate.Release();
        queue.WaitForIdle();
        static_cast<void>(CheckPixels(Ant::D3D12::ReadbackTexturePixels(*output), expandedExtent));
    }
    next->Begin();
    CHECK_THROWS_WITH(Record(*device, *next, pool, *pipeline, expandedExtent, output.get(), nullptr, true),
        Catch::Matchers::ContainsSubstring("injected alias recording failure"));
    next->Abandon();
    next->Begin();
    REQUIRE_NOTHROW(Record(*device, *next, pool, *pipeline, expandedExtent, output.get(), nullptr));
    next->End();
    queue.Execute(*next);
    queue.WaitForIdle();
    CHECK(pool.GetUsage().m_HeapAllocations == 1);
    CHECK(pool.GetUsage().m_HeapReuses == 2);

    HiddenWindow window;
    REQUIRE(window.m_Handle != nullptr);
    constexpr auto swapChainFormat = Format::B8G8R8A8Unorm;
    auto swapChainPipeline = MakePipeline(*device, swapChainFormat);
    auto swapChain = device->CreateSwapChain({.m_NativeWindowHandle = window.m_Handle, .m_Width = initialExtent.m_Width,
        .m_Height = initialExtent.m_Height, .m_Format = swapChainFormat, .m_bEnableVSync = false});
    RenderGraphTransientPool resized(size * 2, 1, RenderGraphTransientMode::Aliased);
    std::array<std::uint64_t, 3> resizeHashes{};
    std::size_t index = 0;
    for (const auto extent : {initialExtent, expandedExtent, initialExtent})
    {
        REQUIRE(SetWindowPos(window.m_Handle, nullptr, 0, 0, static_cast<int>(extent.m_Width), static_cast<int>(extent.m_Height),
            SWP_HIDEWINDOW | SWP_NOACTIVATE | SWP_NOZORDER) != 0);
        swapChain->Resize(extent.m_Width, extent.m_Height);
        next->Begin();
        CheckLifetimes(Record(*device, *next, resized, *swapChainPipeline, extent, nullptr, swapChain.get()), true);
        next->End();
        queue.Execute(*next);
        queue.WaitForIdle();
        resizeHashes[index++] = CheckPixels(Ant::D3D12::ReadbackBackBufferPixels(*swapChain), extent, swapChainFormat);
        swapChain->Present(false);
    }
    // Earlier presentations are drained by Resize. The last one has no following resize.
    queue.WaitForIdle();
    CHECK(resizeHashes[0] == resizeHashes[2]);
    CHECK(resizeHashes[0] != resizeHashes[1]);
    CHECK(resized.GetUsage().m_HeapAllocations == 2);
    CHECK(resized.GetUsage().m_Evictions == 1);
    CHECK(resized.GetUsage().m_HeapReuses == 1);
    CHECK(device->CheckValidationErrors().HasValue());
    std::cout << "AntTransientLifetime " << Ant::Json::Write(Value::FromObject({
        {"blockedFenceBudgetRejections", Value::FromUInt64(pool.GetUsage().m_BudgetRejections)},
        {"recordingFailureRecovered", Value::FromBool(true)}, {"sameExtentPixelHash", Value::FromUInt64(resizeHashes[0])},
        {"resizedPixelHash", Value::FromUInt64(resizeHashes[1])},
        {"resizeAllocations", Value::FromUInt64(resized.GetUsage().m_HeapAllocations)},
        {"resizeHeapReuses", Value::FromUInt64(resized.GetUsage().m_HeapReuses)},
        {"resizeEvictions", Value::FromUInt64(resized.GetUsage().m_Evictions)},
    }), false) << '\n';
}

TEST_CASE("Committed HDR survives in-flight budget pressure through repeated 4K swap-chain resizes",
    "[TransientHeap][Lifetime][HdrResize]")
{
    auto device = Ant::D3D12::CreateD3D12Device({.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    auto& backend = dynamic_cast<Ant::D3D12::D3D12Device&>(*device);
    auto& queue = dynamic_cast<Ant::D3D12::D3D12CommandQueue&>(device->GetGraphicsQueue());
    BudgetTestDevice budgetDevice(*device);
    RenderGraphTransientPool pool(RenderGraphTransientPool::DefaultBudgetBytes, RenderGraphTransientPool::DefaultEntryLimit,
        RenderGraphTransientMode::Committed, RenderGraphTransientBudgetPolicy::WaitForSubmittedWork);

    constexpr Extent initial{1920, 1080};
    constexpr Extent maximized{3840, 2126};
    constexpr Extent intermediate{2560, 1440};
    constexpr Extent full4K{3840, 2160};
    constexpr auto swapChainFormat = Format::B8G8R8A8Unorm;
    HiddenWindow window;
    REQUIRE(window.m_Handle != nullptr);
    auto swapChain = device->CreateSwapChain({.m_NativeWindowHandle = window.m_Handle, .m_Width = initial.m_Width,
        .m_Height = initial.m_Height, .m_Format = swapChainFormat, .m_bEnableVSync = false});
    auto pipeline = MakePipeline(*device, swapChainFormat);
    auto commands = device->CreateCommandList();
    const auto lastSubmitted = queue.GetLastSubmittedFenceValue();
    CHECK_FALSE(queue.WaitForSubmittedFence(lastSubmitted + 1));
    CHECK(queue.GetLastSubmittedFenceValue() == lastSubmitted);
    for (const auto extent : {initial, maximized, intermediate, full4K, initial})
    {
        CAPTURE(extent.m_Width, extent.m_Height);
        swapChain->Resize(extent.m_Width, extent.m_Height);
        auto color = MakeColorDesc(extent, "SwapChainSceneBasePass.HDR", Colors[0]);
        color.m_Format = Format::R16G16B16A16Float;
        const TextureDesc depth{.m_Width = extent.m_Width, .m_Height = extent.m_Height, .m_Format = Format::D24UnormS8Uint,
            .m_Usage = TextureUsage::DepthStencil, .m_DebugName = "SwapChainSceneBasePass.OpaqueDepth"};
        const auto frameBytes = device->GetAllocationBytes(color) + device->GetAllocationBytes(depth);
        REQUIRE(frameBytes > 0);
        const auto before = pool.GetUsage();
        const bool fullWidth = extent.m_Width == maximized.m_Width;
        if (fullWidth)
        {
            REQUIRE(frameBytes * 2 <= before.m_BudgetBytes);
            REQUIRE(frameBytes * 3 > before.m_BudgetBytes);
        }

        {
            QueueGate firstGate(backend, queue);
            std::optional<QueueGate> laterGate;
            auto& budgetQueue = budgetDevice.m_Queue;
            const auto initialWaits = budgetQueue.m_WaitedFences.size();
            for (unsigned frame = 0; frame < 3; ++frame)
            {
                if (fullWidth && frame == 1)
                    laterGate.emplace(backend, queue);
                commands->Begin();
                RenderGraphBuilder graph("HdrResize", &pool);
                const auto hdr = graph.CreateTexture(color);
                const auto opaqueDepth = graph.CreateTexture(depth);
                const auto target = graph.ImportSwapChain({.m_SwapChain = swapChain.get()});
                graph.AddRasterPass({.m_Name = "Opaque", .m_ColorTarget = hdr, .m_DepthTarget = opaqueDepth,
                    .m_ColorClear = color.m_ClearColor}, [](RenderGraphRasterEncoder&) {});
                graph.AddRasterPass({.m_Name = "Display", .m_SwapChainTarget = target, .m_ReadTextures = {hdr}},
                    [hdr, &pipeline](RenderGraphRasterEncoder& raster)
                {
                    const std::array bindings{RenderGraphShaderBinding{.m_Name = "Channel", .m_Texture = hdr}};
                    raster.DrawProgrammable({.m_Pipeline = pipeline.get(), .m_Bindings = bindings, .m_VertexCount = 3});
                });
                const auto lastBeforeRecord = queue.GetLastSubmittedFenceValue();
                REQUIRE_NOTHROW(graph.Execute(budgetDevice, *commands));
                CHECK(queue.GetLastSubmittedFenceValue() == lastBeforeRecord);
                if (fullWidth && frame == 2)
                {
                    REQUIRE(budgetQueue.m_WaitedFences.size() == initialWaits + 1);
                    CHECK(budgetQueue.m_WaitedFences.back() == budgetQueue.m_Submissions[0].m_Fence);
                    CHECK(queue.GetCompletedFenceValue() < budgetQueue.m_Submissions[1].m_Fence);
                }
                commands->End();
                const auto fence = queue.Execute(*commands);
                if (frame == 0)
                    budgetQueue.m_Submissions[0] = {&firstGate, fence};
                else if (fullWidth && frame == 1)
                    budgetQueue.m_Submissions[1] = {&*laterGate, fence};
                if (fullWidth && frame < 2)
                    CHECK(queue.GetCompletedFenceValue() < fence);
            }
            budgetQueue.m_Submissions = {};
        }
        queue.WaitForIdle();
        swapChain->Present(false);

        const auto usage = pool.GetUsage();
        CHECK(usage.m_BudgetRejections == 0);
        CHECK(usage.m_PeakReservedBytes <= usage.m_BudgetBytes);
        if (fullWidth)
            CHECK(usage.m_BudgetWaits > before.m_BudgetWaits);
    }
    queue.WaitForIdle();
    CHECK(budgetDevice.m_Queue.m_IdleWaits == 0);
    CHECK(pool.GetUsage().m_Evictions > 0);
    CHECK(pool.GetUsage().m_Reuses > 0);
    CHECK(device->CheckValidationErrors().HasValue());
}

TEST_CASE("Transient budget waits cannot reclaim a recording lease or cross devices", "[TransientHeap][Lifetime][BudgetFence]")
{
    auto device = Ant::D3D12::CreateD3D12Device({.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    auto& backend = dynamic_cast<Ant::D3D12::D3D12Device&>(*device);
    auto& queue = dynamic_cast<Ant::D3D12::D3D12CommandQueue&>(device->GetGraphicsQueue());
    BudgetTestDevice budgetDevice(*device);
    BudgetTestDevice otherDevice(*device);
    const auto smallTexture = MakeColorDesc({64, 64}, "SmallLease");
    const auto large = MakeColorDesc({1024, 1024}, "LargeLease");
    const auto largeBytes = device->GetAllocationBytes(large);
    REQUIRE(device->GetAllocationBytes(smallTexture) * 2 < largeBytes);
    RenderGraphTransientPool pool(largeBytes, RenderGraphTransientPool::DefaultEntryLimit,
        RenderGraphTransientMode::Committed, RenderGraphTransientBudgetPolicy::WaitForSubmittedWork);
    const auto record = [&](IRHIDevice& recorder, IRHICommandList& commands, const TextureDesc& desc)
    {
        RenderGraphBuilder graph("BudgetFence", &pool);
        const auto target = graph.CreateTexture(desc);
        graph.AddRasterPass({.m_Name = "Clear", .m_ColorTarget = target}, [](RenderGraphRasterEncoder&) {});
        graph.Execute(recorder, commands);
    };
    auto submitted = device->CreateCommandList();
    auto recording = device->CreateCommandList();
    {
        QueueGate gate(backend, queue);
        submitted->Begin();
        record(budgetDevice, *submitted, smallTexture);
        submitted->End();
        const auto fence = queue.Execute(*submitted);
        budgetDevice.m_Queue.m_Submissions[0] = {&gate, fence};

        recording->Begin();
        record(budgetDevice, *recording, smallTexture);
        CHECK_THROWS_WITH(record(budgetDevice, *recording, large), Catch::Matchers::ContainsSubstring("in-flight resources"));
        CHECK_THROWS_WITH(record(otherDevice, *recording, smallTexture), Catch::Matchers::ContainsSubstring("cannot be used across devices"));
        recording->Abandon();
        CHECK(budgetDevice.m_Queue.m_WaitedFences.empty());
        CHECK(budgetDevice.m_Queue.m_IdleWaits == 0);
        CHECK(queue.GetCompletedFenceValue() < fence);
        CHECK(pool.GetUsage().m_BudgetRejections == 1);
        budgetDevice.m_Queue.m_Submissions = {};
    }
    queue.WaitForIdle();
    CHECK(device->CheckValidationErrors().HasValue());
}

TEST_CASE("D3D12 window frame latency preserves presentation, hidden windows and resize", "[RHI][D3D12][WindowFrameWait]")
{
    auto device = Ant::D3D12::CreateD3D12Device({.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    auto& queue = device->GetGraphicsQueue();
    const auto waitUntilReady = [](IRHISwapChain& swapChain)
    {
        const auto deadline = Clock::now() + std::chrono::milliseconds(500);
        while (Clock::now() < deadline)
        {
            const auto opportunity = swapChain.WaitForFrameOpportunity(50);
            if (opportunity == FrameOpportunity::Ready)
                return true;
            if (opportunity == FrameOpportunity::WindowMessages)
            {
                MSG message{};
                while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE))
                {
                    TranslateMessage(&message);
                    DispatchMessageW(&message);
                }
            }
            else if (opportunity != FrameOpportunity::TimedOut)
                return false;
        }
        return false;
    };

    for (const auto maxLatency : {0u, 1u, 2u})
    {
        CAPTURE(maxLatency);
        HiddenWindow window;
        REQUIRE(window.m_Handle != nullptr);
        if (maxLatency == 0)
        {
            HiddenWindow noVsyncWindow;
            REQUIRE(noVsyncWindow.m_Handle != nullptr);
            auto noVsync = device->CreateSwapChain({.m_NativeWindowHandle = noVsyncWindow.m_Handle,
                .m_bEnableVSync = false, .m_MaxWindowFrameLatency = 1});
            CHECK(noVsync->GetActiveWindowFrameLatency() == 0);
            CHECK(noVsync->WaitForFrameOpportunity(0) == FrameOpportunity::Unavailable);
        }
        auto swapChain = device->CreateSwapChain({.m_NativeWindowHandle = window.m_Handle,
            .m_Width = 512, .m_Height = 384, .m_MaxWindowFrameLatency = maxLatency});
        REQUIRE(swapChain->GetActiveWindowFrameLatency() == maxLatency);
        if (maxLatency == 0)
        {
            CHECK(swapChain->WaitForFrameOpportunity(0) == FrameOpportunity::Unavailable);
            continue;
        }
        CHECK(swapChain->WaitForFrameOpportunity(0) == FrameOpportunity::SurfaceUnavailable);

        auto commands = device->CreateCommandList();
        ShowWindow(window.m_Handle, SW_SHOWNOACTIVATE);
        for (const auto extent : {Extent{512, 384}, Extent{448, 320}})
        {
            swapChain->Resize(extent.m_Width, extent.m_Height);
            REQUIRE(swapChain->GetActiveWindowFrameLatency() == maxLatency);
            REQUIRE(waitUntilReady(*swapChain));
            commands->Begin();
            commands->BeginSwapChainRenderPass(*swapChain, ClearColor{.13f, .22f, .34f, 1});
            commands->EndSwapChainRenderPass(*swapChain);
            commands->End();
            queue.Execute(*commands);
            swapChain->Present(true);
            queue.WaitForIdle();
            if (extent.m_Width == 512)
            {
                ShowWindow(window.m_Handle, SW_SHOWMINNOACTIVE);
                CHECK(swapChain->WaitForFrameOpportunity(0) == FrameOpportunity::SurfaceUnavailable);
                ShowWindow(window.m_Handle, SW_SHOWNOACTIVATE);
            }
        }
        ShowWindow(window.m_Handle, SW_HIDE);
        CHECK(swapChain->WaitForFrameOpportunity(0) == FrameOpportunity::SurfaceUnavailable);
    }
    CHECK(device->CheckValidationErrors().HasValue());
}

TEST_CASE("D3D12 heap classes and queried resource alignment guard placement", "[TransientHeap][Validation]")
{
    auto device = Ant::D3D12::CreateD3D12Device({.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    const BufferDesc buffer{.m_SizeInBytes = 16, .m_Usage = BufferUsage::Storage, .m_DebugName = "PlacedBuffer"};
    const auto info = device->GetTransientAllocationInfo(buffer);
    REQUIRE(info.m_Class == TransientHeapClass::Buffer);
    REQUIRE(info.m_Alignment > 0);
    REQUIRE(info.m_Bytes > 0);
    auto heap = device->CreateTransientHeap(info.m_Bytes * 2, info.m_Alignment, TransientHeapClass::Buffer);
    CHECK_THROWS_AS(device->CreatePlacedBuffer(buffer, *heap, 1), std::invalid_argument);
    CHECK_THROWS_AS(device->CreatePlacedBuffer(buffer, *heap, info.m_Bytes * 2), std::invalid_argument);
    CHECK_THROWS_AS(device->CreatePlacedTexture(MakeColorDesc({8, 8}, "WrongHeap"), *heap, 0), std::invalid_argument);
    REQUIRE(device->CreatePlacedBuffer(buffer, *heap, info.m_Alignment) != nullptr);
    CHECK(device->CheckValidationErrors().HasValue());
}
