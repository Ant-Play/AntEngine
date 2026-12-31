#include "D3D12MeshUniformUpload.h"
#include "D3D12DrawBindings.h"
#include "D3D12Device.h"
#include "D3D12RHI.h"
#include "ProjectShaderCompiler.h"

#include <catch_amalgamated.hpp>

#include <algorithm>
#include <array>
#include <stdexcept>

TEST_CASE("D3D12 mesh arguments only reuse live bindings in the current command list",
          "[RHI][D3D12][Bindings]")
{
    struct Sink
    {
        unsigned constants{}, tables{}, vertices{}, indices{};
        void SetGraphicsRootConstantBufferView(UINT, D3D12_GPU_VIRTUAL_ADDRESS) { ++constants; }
        void SetGraphicsRootDescriptorTable(UINT, D3D12_GPU_DESCRIPTOR_HANDLE) { ++tables; }
        void IASetVertexBuffers(UINT, UINT, const D3D12_VERTEX_BUFFER_VIEW*) { ++vertices; }
        void IASetIndexBuffer(const D3D12_INDEX_BUFFER_VIEW*) { ++indices; }
    } sink;
    Ant::D3D12::D3D12DrawBindings state;
    D3D12_VERTEX_BUFFER_VIEW vertex{0x5000, 600, 20};
    D3D12_INDEX_BUFFER_VIEW index{0x6000, 144, DXGI_FORMAT_R32_UINT};
    const auto set = [&] {
        state.Constant(sink, 1, 0x100);
        state.Table(sink, 3, {0x200});
        state.Geometry(sink, vertex, index);
    };
    state.Begin(true);
    set();
    set();
    CHECK(state.Writes() == 4);
    CHECK(state.Reuses() == 4);
    state.InvalidateTables();
    set();
    CHECK(sink.tables == 2);
    CHECK(sink.constants == 1);
    CHECK(sink.vertices == 1);
    CHECK(sink.indices == 1);
    state.Constant(sink, 3, 0x200);
    state.Table(sink, 3, {0x200});
    state.Constant(sink, 1, 0x300);
    CHECK(sink.tables == 3);
    CHECK(sink.constants == 3);
    vertex.StrideInBytes = 24;
    state.Geometry(sink, vertex, index);
    vertex.BufferLocation += 256;
    index.Format = DXGI_FORMAT_R16_UINT;
    state.Geometry(sink, vertex, index);
    vertex.SizeInBytes = 120;
    index.SizeInBytes = 72;
    state.Geometry(sink, vertex, index);
    CHECK(sink.vertices == 4);
    CHECK(sink.indices == 3);
    state.Invalidate();
    set();
    CHECK(sink.vertices == 5);
    CHECK(sink.indices == 4);
    CHECK(sink.tables == 4);
    CHECK(sink.constants == 4);
    state.Begin(false);
    set();
    set();
    CHECK(state.Writes() == 8);
    CHECK(state.Reuses() == 0);
    state.Begin(true);
    set();
    CHECK(state.Writes() == 4);
    CHECK(state.Reuses() == 0);
}

TEST_CASE("D3D12 mesh uniform upload aligns constant buffer slices", "[RHI][D3D12]")
{
    CHECK(Ant::D3D12::D3D12ConstantBufferAlignment == 256u);
    CHECK(Ant::D3D12::AlignConstantBufferSize(0) == 0u);
    CHECK(Ant::D3D12::AlignConstantBufferSize(1) == 256u);
    CHECK(Ant::D3D12::AlignConstantBufferSize(255) == 256u);
    CHECK(Ant::D3D12::AlignConstantBufferSize(256) == 256u);
    CHECK(Ant::D3D12::AlignConstantBufferSize(257) == 512u);

    CHECK(
        Ant::D3D12::AlignConstantBufferSize(sizeof(Ant::D3D12::D3D12MeshPrimitiveUniformConstants)) %
            Ant::D3D12::D3D12ConstantBufferAlignment ==
        0u);
    CHECK(
        Ant::D3D12::AlignConstantBufferSize(sizeof(Ant::D3D12::D3D12MeshViewUniformConstants)) %
            Ant::D3D12::D3D12ConstantBufferAlignment ==
        0u);
    CHECK(
        Ant::D3D12::AlignConstantBufferSize(sizeof(Ant::D3D12::D3D12ForwardLightUniformConstants)) %
            Ant::D3D12::D3D12ConstantBufferAlignment ==
        0u);
}

TEST_CASE("D3D12 mesh uniform upload packs explicit primitive and view fields", "[RHI][D3D12]")
{
    Ant::RHI::MeshUniformData uniformData;
    uniformData.m_Primitive.m_LocalToWorld[12] = 4.0f;
    uniformData.m_Primitive.m_NormalToWorld[0] = 0.5f;
    uniformData.m_Primitive.m_NormalToWorld[5] = 1.0f;
    uniformData.m_Primitive.m_NormalToWorld[10] = 2.0f;
    uniformData.m_Primitive.m_PreviousLocalToWorld[13] = -2.0f;
    uniformData.m_Primitive.m_BoundsOrigin[1] = 5.0f;
    uniformData.m_Primitive.m_BoundsExtent[2] = 6.0f;
    uniformData.m_Primitive.m_BoundsRadius = 7.0f;
    uniformData.m_Primitive.m_MaterialBaseColor[0] = 0.125f;
    uniformData.m_Primitive.m_MaterialBaseColor[1] = 0.25f;
    uniformData.m_Primitive.m_MaterialBaseColor[2] = 0.5f;
    uniformData.m_Primitive.m_MaterialBaseColor[3] = 1.0f;
    uniformData.m_Primitive.m_PrimitiveIndex = 42u;
    uniformData.m_Primitive.m_PrimitiveGeneration = 9u;
    uniformData.m_Primitive.m_Flags = 3u;
    uniformData.m_View.m_View[0] = 11.0f;
    uniformData.m_View.m_Projection[5] = 12.0f;
    uniformData.m_View.m_ViewProjection[10] = 13.0f;
    uniformData.m_View.m_PreviousViewProjection[15] = 14.0f;
    uniformData.m_View.m_CameraWorldPosition[0] = 15.0f;
    uniformData.m_View.m_ViewportSize[2] = 640.0f;
    uniformData.m_View.m_TemporalJitter[0] = 0.25f;
    uniformData.m_ForwardLight.m_DirectionAndEnabled[2] = -1.0f;
    uniformData.m_ForwardLight.m_DirectionAndEnabled[3] = 1.0f;
    uniformData.m_ForwardLight.m_ColorAndIntensity[0] = 0.75f;
    uniformData.m_ForwardLight.m_ColorAndIntensity[3] = 2.0f;

    const Ant::D3D12::D3D12MeshPrimitiveUniformConstants primitiveConstants =
        Ant::D3D12::MakeD3D12MeshPrimitiveUniformConstants(uniformData.m_Primitive);
    const Ant::D3D12::D3D12MeshViewUniformConstants viewConstants =
        Ant::D3D12::MakeD3D12MeshViewUniformConstants(uniformData.m_View);
    const Ant::D3D12::D3D12ForwardLightUniformConstants lightConstants =
        Ant::D3D12::MakeD3D12ForwardLightUniformConstants(uniformData.m_ForwardLight);

    CHECK(primitiveConstants.m_LocalToWorld[12] == Catch::Approx(4.0f));
    CHECK(primitiveConstants.m_NormalToWorld[0] == Catch::Approx(0.5f));
    CHECK(primitiveConstants.m_NormalToWorld[5] == Catch::Approx(1.0f));
    CHECK(primitiveConstants.m_NormalToWorld[10] == Catch::Approx(2.0f));
    CHECK(primitiveConstants.m_PreviousLocalToWorld[13] == Catch::Approx(-2.0f));
    CHECK(primitiveConstants.m_BoundsOrigin[1] == Catch::Approx(5.0f));
    CHECK(primitiveConstants.m_BoundsExtent[2] == Catch::Approx(6.0f));
    CHECK(primitiveConstants.m_BoundsRadiusAndPadding[0] == Catch::Approx(7.0f));
    CHECK(primitiveConstants.m_MaterialBaseColor[0] == Catch::Approx(0.125f));
    CHECK(primitiveConstants.m_MaterialBaseColor[1] == Catch::Approx(0.25f));
    CHECK(primitiveConstants.m_MaterialBaseColor[2] == Catch::Approx(0.5f));
    CHECK(primitiveConstants.m_MaterialBaseColor[3] == Catch::Approx(1.0f));
    CHECK(primitiveConstants.m_PrimitiveIds[0] == 42u);
    CHECK(primitiveConstants.m_PrimitiveIds[1] == 9u);
    CHECK(primitiveConstants.m_PrimitiveIds[2] == 3u);

    CHECK(viewConstants.m_View[0] == Catch::Approx(11.0f));
    CHECK(viewConstants.m_Projection[5] == Catch::Approx(12.0f));
    CHECK(viewConstants.m_ViewProjection[10] == Catch::Approx(13.0f));
    CHECK(viewConstants.m_PreviousViewProjection[15] == Catch::Approx(14.0f));
    CHECK(viewConstants.m_CameraWorldPosition[0] == Catch::Approx(15.0f));
    CHECK(viewConstants.m_ViewportSize[2] == Catch::Approx(640.0f));
    CHECK(viewConstants.m_TemporalJitter[0] == Catch::Approx(0.25f));

    CHECK(lightConstants.m_DirectionAndEnabled[2] == Catch::Approx(-1.0f));
    CHECK(lightConstants.m_DirectionAndEnabled[3] == Catch::Approx(1.0f));
    CHECK(lightConstants.m_ColorAndIntensity[0] == Catch::Approx(0.75f));
    CHECK(lightConstants.m_ColorAndIntensity[3] == Catch::Approx(2.0f));
}

TEST_CASE("D3D12 mixed transfers consume aligned page tails without tearing a row",
    "[RHI][D3D12][UploadPressure]")
{
    using namespace Ant::RHI;
    using namespace Ant::D3D12;
    auto rhi = CreateD3D12Device({.m_bEnableDebugLayer = false});
    auto* device = dynamic_cast<D3D12Device&>(*rhi).GetNativeDevice();
    constexpr std::size_t page = 65536;
    D3D12TransientUniformAllocator constants;
    std::vector<std::byte> payload(page + 1);
    CHECK_THROWS_AS(constants.Upload(device, payload.data(), payload.size(), RecordingUploadKind::Primitive),
        std::invalid_argument);
    REQUIRE(constants.Upload(device, payload.data(), page, RecordingUploadKind::Primitive) != 0);
    payload[1] = std::byte{6};
    REQUIRE(constants.Upload(device, payload.data(), page, RecordingUploadKind::Primitive) != 0);
    CHECK(constants.GetUsage().m_UsedBytes == 2 * page);
    D3D12FrameUploadArena arena(page, 2 * page, "mixed transfer");
    arena.ReservePages(device, 2);
    CHECK(arena.GetUsage().m_UsedBytes == 0);
    CHECK(arena.GetUsage().m_ReservedBytes == 2 * page);
    CHECK_THROWS_AS(arena.ReservePages(device, 3), std::invalid_argument);
    std::vector<std::byte> bytes(page);
    CHECK_THROWS_AS(arena.TransferCapacity(512, 0), std::invalid_argument);
    CHECK_THROWS_AS(arena.TransferCapacity(3), std::invalid_argument);
    CHECK_THROWS_AS(arena.TransferCapacity(512, page + 1), std::invalid_argument);
    for (int round = 0; round < 2; ++round)
    {
        const auto first = arena.UploadRegion(device, RecordingUploadKind::BufferTransfer, std::span(bytes).first(17), 16);
        REQUIRE(first.m_Offset == 0);
        CHECK(arena.TransferCapacity(16) == page - 32);
        constexpr std::size_t pitch = 768;
        const auto rows = arena.TransferCapacity(512, pitch);
        REQUIRE(rows == (page - 512) / pitch);
        const auto tile = arena.UploadRegion(device, RecordingUploadKind::TextureTransfer, std::span(bytes).first(rows * pitch), 512);
        CHECK(tile.m_Buffer == first.m_Buffer);
        CHECK(tile.m_Offset == 512);
        CHECK(arena.TransferCapacity(512, pitch) == page / pitch);
        const auto tail = arena.TransferCapacity(16);
        REQUIRE(tail == 512);
        CHECK(arena.UploadRegion(device, RecordingUploadKind::BufferTransfer, std::span(bytes).first(tail), 16).m_Buffer == first.m_Buffer);
        CHECK(arena.TransferCapacity(16) == page);
        CHECK(arena.UploadRegion(device, RecordingUploadKind::BufferTransfer, bytes, 16).m_Buffer != first.m_Buffer);
        CHECK(arena.GetUsage().m_UsedBytes == page * 2);
        arena.Reset();
    }
}

TEST_CASE("D3D12 row staging skips source and target padding and rejects partial rows",
    "[RHI][D3D12][UploadPressure]")
{
    using namespace Ant::RHI;
    using namespace Ant::D3D12;
    auto rhi = CreateD3D12Device({.m_bEnableDebugLayer = false});
    auto* device = dynamic_cast<D3D12Device&>(*rhi).GetNativeDevice();
    D3D12FrameUploadArena arena(65536, 65536, "pitched rows");
    constexpr auto pitch = 300u;
    std::vector<std::byte> data(pitch * 72, std::byte{0xa3});
    CHECK_THROWS_AS(arena.UploadTextureRows(device, data, 301, pitch, 512), std::invalid_argument);
    CHECK_THROWS_AS(arena.UploadTextureRows(device, std::span(data).subspan(1), 288, pitch, 512), std::invalid_argument);
    CHECK_THROWS_AS(arena.UploadTextureRows(device, data, 288, pitch, 320), std::invalid_argument);
    const auto first = arena.UploadTextureRows(device, data, 288, pitch, 512);
    REQUIRE(first.m_Buffer);
    CHECK(first.m_Offset == 0);
    CHECK(arena.GetUsage().m_UsedBytes == 72*512);
    CHECK(arena.GetUsage().m_CopiedBytes == 72*288);

    D3D12TransientUniformAllocator uniforms;
    std::array<std::uint32_t, 8> pattern{};
    const auto original = uniforms.Upload(device, pattern.data(), sizeof(pattern));
    for (std::uint32_t i = 1; i <= 5000; ++i)
    {
        pattern[3] = i;
        REQUIRE(uniforms.Upload(device, pattern.data(), sizeof(pattern)) != original);
    }
    pattern[3] = 0;
    CHECK(uniforms.Upload(device, pattern.data(), sizeof(pattern)) == original);
    CHECK(uniforms.Upload(device, pattern.data(), sizeof(pattern), RecordingUploadKind::View) != original);
    uniforms.Reset();
    CHECK(uniforms.GetUsage().m_UsedBytes == 0);
    REQUIRE(uniforms.Upload(device, pattern.data(), sizeof(pattern)) != 0);
    CHECK(uniforms.GetUsage().m_CopiedBytes == sizeof(pattern));
}

TEST_CASE("D3D12 upload budget failure identifies the actual arena and requests",
    "[RHI][D3D12][UploadPressure]")
{
    using namespace Ant::RHI;
    using namespace Ant::D3D12;
    auto rhi = CreateD3D12Device({.m_bEnableDebugLayer = false});
    auto& device = dynamic_cast<D3D12Device&>(*rhi);
    D3D12FrameUploadArena arena(64 * 1024, 64 * 1024, "test transfer");
    std::vector<std::byte> bytes(64 * 1024, std::byte{0x3d});
    REQUIRE(arena.UploadRegion(device.GetNativeDevice(), RecordingUploadKind::BufferTransfer, bytes, 16).m_Offset == 0);
    try
    {
        (void)arena.UploadRegion(device.GetNativeDevice(), RecordingUploadKind::TextureTransfer,
            std::span(bytes).first(32), 512);
        FAIL("budget should reject a second allocation");
    }
    catch (const std::overflow_error& error)
    {
        const std::string_view diagnostic(error.what());
        CHECK(diagnostic.find("requestType=textureTransfer requestBytes=32") != std::string_view::npos);
        CHECK(diagnostic.find("usedBytes=65536") != std::string_view::npos);
        CHECK(diagnostic.find("limitBytes=65536") != std::string_view::npos);
        CHECK(diagnostic.find("bufferTransfer={requests:1, allocations:1") != std::string_view::npos);
        CHECK(diagnostic.find("textureTransfer={requests:1, allocations:0") != std::string_view::npos);
    }
    arena.Reset();
    CHECK(arena.GetUsage().m_UsedBytes == 0);
    CHECK(arena.GetUsage().m_ContextPeakUsedBytes == 64 * 1024);
    CHECK(arena.GetUsage().m_ReservedBytes == 64 * 1024);
}

TEST_CASE("D3D12 shares actual skinned constants across shadow tiles and keeps transfer pages independent",
    "[RHI][D3D12][UploadPressure][Validation]")
{
    using namespace Ant::RHI;
    using namespace Ant::D3D12;
    using Ant::Render::PackedSkinnedMeshVertex;
    auto rhi = CreateD3D12Device({.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    auto& device = dynamic_cast<D3D12Device&>(*rhi);
    auto& queue = dynamic_cast<D3D12CommandQueue&>(rhi->GetGraphicsQueue());
    auto commands = rhi->CreateCommandList();
    auto atlas = rhi->CreateTexture({.m_Width = 192, .m_Height = 128, .m_Format = Format::D32Float,
        .m_Usage = TextureUsage::DepthStencil | TextureUsage::ShaderResource, .m_DebugName = "Pressure atlas"});
    auto texture = rhi->CreateTexture({.m_Width = 137, .m_Height = 600, .m_Format = Format::R8G8B8A8Unorm,
        .m_Usage = TextureUsage::ShaderResource, .m_DebugName = "Pressure texture transfer"});
    const TextureDesc outputDesc{.m_Width = 64, .m_Height = 64, .m_Format = Format::R8G8B8A8Unorm,
        .m_Usage = TextureUsage::RenderTarget, .m_DebugName = "Pressure readback"};
    auto depthResult = rhi->CreateTexture(outputDesc);
    auto color = rhi->CreateTexture(outputDesc);
    auto sampler = rhi->CreateSampler({.m_Filter = SamplerFilter::Point});
    constexpr std::size_t TransferBytes = 600000;
    auto transferBuffer = rhi->CreateBuffer({TransferBytes, BufferUsage::Storage, "Pressure transfer buffer"});
    auto host = rhi->CreateBuffer({TransferBytes, BufferUsage::HostRead, "Pressure CPU readback"});
    std::vector<std::byte> transferBytes(TransferBytes, std::byte{0x59});
    std::vector<std::byte> textureBytes(137 * 600 * 4, std::byte{0x7f});

    const auto vertex = [](float x, float y)
    {
        return PackedSkinnedMeshVertex{{{x, y, .25f}, {.5f, .5f}, {0, 0, 1}, {1, 0, 0, 1}},
            {0, 0, 0, 0}, {1, 0, 0, 0}};
    };
    const std::array vertices{vertex(-.82f, -.9f), vertex(-.82f, .9f), vertex(-.25f, -.9f), vertex(-.25f, .9f)};
    const std::array<std::uint32_t, 6> indices{0, 1, 2, 2, 1, 3};
    const BufferInitialData vertexData{vertices.data(), sizeof(vertices)};
    const BufferInitialData indexData{indices.data(), sizeof(indices)};
    auto vb = rhi->CreateBuffer({sizeof(vertices), BufferUsage::Vertex, "Pressure skin vertices"}, &vertexData);
    auto ib = rhi->CreateBuffer({sizeof(indices), BufferUsage::Index, "Pressure skin indices"}, &indexData);
    MeshSkinPalette skin;
    for (std::size_t i = 0; i < 16; i += 5)
    {
        skin.m_Matrices[0][i] = 1.0f;
        skin.m_NormalMatrices[0][i] = 1.0f;
    }
    DrawMeshDesc draw{.m_VertexBuffer = vb.get(), .m_IndexBuffer = ib.get(),
        .m_VertexStrideInBytes = sizeof(PackedSkinnedMeshVertex), .m_VertexCount = 4, .m_IndexCount = 3,
        .m_SkinPalette = &skin};
    const MaterialBinding opaque{.m_bDoubleSided = true};
    const MaterialBinding masked{.m_BaseColor = {texture->GetDefaultShaderResourceView(), sampler.get()},
        .m_Flags = MaterialBindingFlags::HasAlbedoTexture, .m_AlphaCutoff = .25f, .m_bDoubleSided = true};
    const auto shader = std::filesystem::path(ANT_PROGRAMMABLE_SHADER_TEST_SOURCES) / "UploadPressureDepthRead.ash";
    const auto vs = CompileShaderFile(shader, "VSMain", ShaderStage::Vertex);
    const auto ps = CompileShaderFile(shader, "PSMain", ShaderStage::Pixel);
    auto depthPipeline = rhi->CreateGraphicsPipeline({.m_VertexShader = {vs}, .m_PixelShader = {ps},
        .m_ColorFormat = Format::R8G8B8A8Unorm, .m_CullMode = CullMode::None});

    commands->Begin();
    commands->Transition({transferBuffer.get(), ResourceAccess::Unknown, ResourceAccess::CopyDest});
    commands->UploadBufferRange(*transferBuffer, 0, transferBytes);
    commands->Transition({transferBuffer.get(), ResourceAccess::CopyDest, ResourceAccess::CopySource});
    commands->CopyBuffer(*transferBuffer, 0, *host, 0, TransferBytes);
    commands->Transition({texture.get(), ResourceAccess::ShaderResource, ResourceAccess::CopyDest});
    commands->UploadTextureRegion(*texture, 0, 0, 137, 600, 137 * 4, textureBytes);
    commands->Transition({texture.get(), ResourceAccess::CopyDest, ResourceAccess::ShaderResource});
    commands->BeginTextureRenderPass({.m_DepthAttachment = {.m_bEnabled = true, .m_Format = Format::D32Float},
        .m_DepthTarget = atlas.get()});
    MeshUniformData uniform;
    constexpr std::uint32_t Pages = 96;
    constexpr std::uint32_t DrawsPerPage = 32;
    for (std::uint32_t page = 0; page < Pages; ++page)
    {
        ViewportDesc rect(16, 16);
        rect.m_X = static_cast<float>((page % 12) * 16);
        rect.m_Y = static_cast<float>((page / 12) * 16);
        commands->BeginDepthTile(rect);
        uniform.m_View.m_ViewProjection[12] = static_cast<float>(page) * .0005f;
        commands->SetMeshUniformData(uniform);
        for (std::uint32_t section = 0; section < DrawsPerPage; ++section)
        {
            commands->SetMaterialBinding(section % 2 ? masked : opaque);
            draw.m_StartIndex = section % 2 * 3;
            commands->DrawMesh(draw);
        }
    }
    commands->EndTextureRenderPass();
    commands->Transition({atlas.get(), ResourceAccess::DepthWrite, ResourceAccess::ShaderResource});
    commands->BeginTextureRenderPass({.m_ColorTarget = depthResult.get()});
    const std::array depthBinding{ShaderBinding{.m_Name = "DepthAtlas", .m_Texture = atlas.get()}};
    commands->DrawProgrammable({.m_Pipeline = depthPipeline.get(), .m_Bindings = depthBinding, .m_VertexCount = 3});
    commands->EndTextureRenderPass();

    commands->BeginTextureRenderPass({.m_ColorTarget = color.get()});
    commands->SetMaterialBinding(opaque);
    uniform.m_View.m_ViewProjection[12] = 0.0f;
    for (std::uint32_t section = 0; section < 4; ++section)
    {
        const bool right = section >= 2;
        // Reuse the same backing address, with a different pose after the first pair of sections.
        skin.m_Matrices[0][12] = right ? 1.10f : 0.0f;
        uniform.m_Primitive.m_MaterialBaseColor[0] = right ? 0.0f : 1.0f;
        uniform.m_Primitive.m_MaterialBaseColor[1] = right ? 1.0f : 0.0f;
        uniform.m_Primitive.m_MaterialBaseColor[2] = 0.0f;
        commands->SetMeshUniformData(uniform);
        draw.m_StartIndex = section % 2 * 3;
        commands->DrawMesh(draw);
    }
    commands->EndTextureRenderPass();
    const auto usage = commands->GetRecordingResourceUsage();
    const auto& constants = usage.m_ConstantUploads;
    const auto& transfers = usage.m_TransferUploads;
    const auto& skinStats = constants.m_Kinds[static_cast<std::size_t>(RecordingUploadKind::SkinPalette)];
    const auto& viewStats = constants.m_Kinds[static_cast<std::size_t>(RecordingUploadKind::View)];
    const auto& lights = constants.m_Kinds[static_cast<std::size_t>(RecordingUploadKind::ForwardLight)];
    CHECK(usage.m_MeshBindingWrites > 0);
    CHECK(usage.m_MeshBindingReuses > 0);
    CHECK(skinStats.m_RequestedBytes > constants.m_LimitBytes);
    CHECK(skinStats.m_Requests == Pages * DrawsPerPage + 4);
    CHECK(skinStats.m_Allocations == 2);
    CHECK(skinStats.m_Reuses == skinStats.m_Requests - 2);
    CHECK(viewStats.m_Allocations == Pages);
    CHECK(lights.m_Requests == 4);
    CHECK(lights.m_Allocations == 1);
    CHECK(constants.m_UsedBytes < 128 * 1024);
    CHECK(constants.m_ContextPeakUsedBytes == constants.m_UsedBytes);
    CHECK(transfers.m_UsedBytes > 1024 * 1024);
    CHECK(transfers.m_UsedBytes <= transfers.m_LimitBytes);
    CHECK(usage.m_UploadBytes == constants.m_CopiedBytes + transfers.m_CopiedBytes);
    commands->End();

    ComPtr<ID3D12Fence> gate;
    ThrowIfFailed(device.GetNativeDevice()->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate)),
        "Create upload stress fence gate");
    ThrowIfFailed(queue.GetNativeQueue()->Wait(gate.Get(), 1), "Gate upload stress submission");
    struct OpenGateOnExit
    {
        ID3D12Fence* m_Gate;
        ~OpenGateOnExit() { (void)m_Gate->Signal(1); }
    } allowCompletion{gate.Get()};
    const auto frameFence = queue.Execute(*commands);
    REQUIRE(queue.GetCompletedFenceValue() < frameFence);
    commands->Begin();
    CHECK(commands->GetRecordingResourceUsage().m_ConstantUploads.m_UsedBytes == 0);
    CHECK(commands->GetRecordingResourceUsage().m_TransferUploads.m_UsedBytes == 0);
    commands->BeginTextureRenderPass({.m_ColorTarget = color.get()});
    skin.m_Matrices[0][12] = .31f;
    commands->SetMeshUniformData(uniform);
    commands->SetMaterialBinding(opaque);
    commands->DrawMesh(draw);
    commands->EndTextureRenderPass();
    commands->Abandon();
    ThrowIfFailed(gate->Signal(1), "Release upload stress fence gate");
    queue.WaitForIdle();

    const auto rgba = [](const D3D12TextureReadback& image, std::uint32_t x, std::uint32_t y)
    {
        const auto offset = static_cast<std::size_t>(y) * image.m_RowPitchInBytes + x * 4;
        REQUIRE(image.m_Pixels.size() >= offset + 4);
        return std::array{image.m_Pixels[offset], image.m_Pixels[offset + 1], image.m_Pixels[offset + 2], image.m_Pixels[offset + 3]};
    };
    const auto surface = ReadbackTexturePixels(*color);
    CHECK((rgba(surface, 16, 32) == std::array<std::uint8_t, 4>{255, 0, 0, 255}));
    CHECK((rgba(surface, 48, 32) == std::array<std::uint8_t, 4>{0, 255, 0, 255}));
    CHECK((rgba(surface, 32, 32) == std::array<std::uint8_t, 4>{0, 0, 0, 255}));
    const auto depth = ReadbackTexturePixels(*depthResult);
    CHECK(rgba(depth, 8, 32)[0] == Catch::Approx(64).margin(1));
    CHECK(rgba(depth, 32, 32)[0] == Catch::Approx(64).margin(1));
    CHECK(rgba(depth, 56, 32)[0] == 255);
    CHECK((rgba(ReadbackTexturePixels(*texture), 136, 599) == std::array<std::uint8_t, 4>{127, 127, 127, 127}));
    std::vector<std::byte> copiedBuffer(TransferBytes);
    REQUIRE(host->ReadBytes(frameFence, 0, copiedBuffer));
    CHECK(copiedBuffer == transferBytes);
    CHECK(rhi->CheckValidationErrors().HasValue());
}

TEST_CASE("Opaque virtual texture early depth skips occluded page feedback and preserves visible and masked draws",
    "[RHI][D3D12][Depth][VirtualTexture][Validation]")
{
    using namespace Ant::RHI;
    using namespace Ant::D3D12;
    using Ant::Render::PackedStaticMeshVertex;
    auto rhi = CreateD3D12Device({.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    REQUIRE(rhi);
    auto commands = rhi->CreateCommandList();
    constexpr std::uint32_t size = 32;
    auto output = rhi->CreateTexture({.m_Width = size, .m_Height = size, .m_Format = Format::R8G8B8A8Unorm,
        .m_Usage = TextureUsage::RenderTarget, .m_DebugName = "Early VT depth color"});
    const std::array vertices{
        PackedStaticMeshVertex{{-1, -1, 0}, {.5f, .5f}, {0, 0, 1}},
        PackedStaticMeshVertex{{-1, 1, 0}, {.5f, .5f}, {0, 0, 1}},
        PackedStaticMeshVertex{{1, -1, 0}, {.5f, .5f}, {0, 0, 1}},
        PackedStaticMeshVertex{{1, 1, 0}, {.5f, .5f}, {0, 0, 1}}};
    const std::array<std::uint32_t, 6> indices{0, 1, 2, 2, 1, 3};
    const BufferInitialData vertexData{vertices.data(), sizeof(vertices)}, indexData{indices.data(), sizeof(indices)};
    auto vb = rhi->CreateBuffer({sizeof(vertices), BufferUsage::Vertex, "Early VT depth vertices"}, &vertexData);
    auto ib = rhi->CreateBuffer({sizeof(indices), BufferUsage::Index, "Early VT depth indices"}, &indexData);
    const DrawMeshDesc draw{.m_VertexBuffer = vb.get(), .m_IndexBuffer = ib.get(),
        .m_VertexStrideInBytes = sizeof(PackedStaticMeshVertex), .m_VertexCount = 4, .m_IndexCount = 6};

    constexpr std::uint32_t pageExtent = 72;
    std::vector<std::uint8_t> atlasPixels(pageExtent * pageExtent * 4);
    for (std::size_t i = 1; i < atlasPixels.size(); i += 4)
        atlasPixels[i] = 255;
    const TextureInitialData atlasData{atlasPixels.data(), atlasPixels.size(), pageExtent * 4};
    auto atlas = rhi->CreateTexture({.m_Width = pageExtent, .m_Height = pageExtent, .m_Format = Format::R8G8B8A8Unorm,
        .m_Usage = TextureUsage::ShaderResource, .m_DebugName = "Early VT green page"}, &atlasData);
    const std::array<std::uint8_t, 4> tailPixel{0, 0, 255, 0};
    const TextureInitialData tailData{tailPixel.data(), tailPixel.size(), 4};
    auto tail = rhi->CreateTexture({.m_Format = Format::R8G8B8A8Unorm,
        .m_Usage = TextureUsage::ShaderResource, .m_DebugName = "Early VT blue tail"}, &tailData);
    auto sampler = rhi->CreateSampler({.m_Filter = SamplerFilter::Point});
    const std::array<std::uint32_t, 7> pageWords{1, 1, 64, 64, 0, 1, 1};
    const BufferInitialData pageData{pageWords.data(), sizeof(pageWords)};
    auto table = rhi->CreateBuffer({sizeof(pageWords), BufferUsage::Storage, "Early VT page table"}, &pageData);

    enum class Case { Visible, Occluded, Masked };
    const auto drawCase = [&](Case mode) {
        const std::uint32_t clear = 0;
        const BufferInitialData clearData{&clear, sizeof(clear)};
        auto feedback = rhi->CreateBuffer({4, BufferUsage::Storage, "Early VT feedback"}, &clearData);
        auto host = rhi->CreateBuffer({4, BufferUsage::HostRead, "Early VT feedback readback"});
        MaterialBinding vt{.m_BaseColor = {tail->GetDefaultShaderResourceView(), sampler.get()},
            .m_Flags = MaterialBindingFlags::HasAlbedoTexture,
            .m_AlphaCutoff = mode == Case::Masked ? .5f : -1.0f, .m_bDoubleSided = true};
        vt.m_VirtualTextures[0] = {atlas->GetDefaultShaderResourceView(), table.get(), feedback.get()};
        const MaterialBinding opaque{.m_bDoubleSided = true};
        const auto submit = [&](const MaterialBinding& binding, float depth, float green, float blue) {
            MeshUniformData uniforms;
            uniforms.m_Primitive.m_LocalToWorld[14] = depth;
            uniforms.m_Primitive.m_MaterialBaseColor[1] = green;
            uniforms.m_Primitive.m_MaterialBaseColor[2] = blue;
            commands->SetMeshUniformData(uniforms);
            commands->SetMaterialBinding(binding);
            commands->DrawMesh(draw);
        };
        commands->Begin();
        commands->Transition({table.get(), table->GetCurrentAccess(), ResourceAccess::ShaderResource});
        commands->Transition({feedback.get(), feedback->GetCurrentAccess(), ResourceAccess::UnorderedAccess});
        commands->BeginTextureRenderPass({.m_ColorTarget = output.get(), .m_DepthAttachment = {.m_bEnabled = true}});
        if (mode == Case::Occluded)
            submit(opaque, .25f, 0, 0);
        submit(vt, mode == Case::Masked ? .25f : .75f, 1, 1);
        if (mode == Case::Masked)
            submit(opaque, .75f, 0, 0);
        commands->EndTextureRenderPass();
        commands->Transition({feedback.get(), ResourceAccess::UnorderedAccess, ResourceAccess::CopySource});
        commands->CopyBuffer(*feedback, 0, *host, 0, 4);
        commands->End();
        const auto fence = rhi->GetGraphicsQueue().Execute(*commands);
        rhi->GetGraphicsQueue().WaitForIdle();
        std::uint32_t flags = 0;
        REQUIRE(host->ReadBytes(fence, 0, std::as_writable_bytes(std::span{&flags, 1})));
        const auto image = ReadbackTexturePixels(*output);
        const auto center = (size / 2) * image.m_RowPitchInBytes + (size / 2) * 4;
        REQUIRE(image.m_Pixels.size() >= center + 4);
        const bool visibleVirtual = mode == Case::Visible;
        CHECK(image.m_Pixels[center] == (visibleVirtual ? 0 : 255));
        CHECK(image.m_Pixels[center + 1] == (visibleVirtual ? 255 : 0));
        CHECK(image.m_Pixels[center + 2] == 0);
        return flags;
    };
    wchar_t overrideValue[2]{};
    const bool reference = GetEnvironmentVariableW(L"ANT_RENDER_DISABLE_EARLY_VT_DEPTH", overrideValue, 2) == 1 &&
        overrideValue[0] == L'1';
    CHECK(drawCase(Case::Visible) == 1);
    CHECK(drawCase(Case::Occluded) == (reference ? 1 : 0));
    CHECK(drawCase(Case::Masked) == 1);
    CHECK(rhi->CheckValidationErrors().HasValue());
}

TEST_CASE("Camera depth reads virtual coverage without feedback or shadow depth bias", "[RHI][D3D12][Depth][Validation]")
{
    using namespace Ant::RHI;
    using namespace Ant::D3D12;
    using Ant::Render::PackedSkinnedMeshVertex;
    auto rhi = CreateD3D12Device({.m_bEnableDebugLayer = true, .m_bRequireValidation = true});
    REQUIRE(rhi);
    auto commands = rhi->CreateCommandList();

    const auto vertex = [](float x, float y, float u) {
        return PackedSkinnedMeshVertex{{{x, y, .5f + x * .25f}, {u, .5f}, {0, 0, 1}, {1, 0, 0, 1}},
            {0, 0, 0, 0}, {1, 0, 0, 0}};
    };
    const std::array vertices{vertex(-1, -1, .25f), vertex(-1, 1, .25f), vertex(0, -1, .25f), vertex(0, 1, .25f),
        vertex(0, -1, .75f), vertex(0, 1, .75f), vertex(1, -1, .75f), vertex(1, 1, .75f)};
    const std::array<std::uint32_t, 12> indices{0, 1, 2, 2, 1, 3, 4, 5, 6, 6, 5, 7};
    const BufferInitialData vertexData{vertices.data(), sizeof(vertices)}, indexData{indices.data(), sizeof(indices)};
    auto vb = rhi->CreateBuffer({sizeof(vertices), BufferUsage::Vertex, "Camera depth geometry"}, &vertexData);
    auto ib = rhi->CreateBuffer({sizeof(indices), BufferUsage::Index, "Camera depth indices"}, &indexData);
    MeshSkinPalette skin;
    for (std::size_t i = 0; i < 16; i += 5)
        skin.m_Matrices[0][i] = 1.0f;
    skin.m_Matrices[0][14] = .0625f;
    const DrawMeshDesc draw{.m_VertexBuffer = vb.get(), .m_IndexBuffer = ib.get(), .m_VertexStrideInBytes = sizeof(vertices[0]),
        .m_VertexCount = 8, .m_IndexCount = 12, .m_SkinPalette = &skin};

    constexpr std::uint32_t pageExtent = 72;
    std::vector<std::uint8_t> pagePixels(pageExtent * pageExtent * 4);
    for (std::uint32_t y = 0; y < pageExtent; ++y)
        for (std::uint32_t x = 0; x < pageExtent / 2; ++x)
            pagePixels[(y * pageExtent + x) * 4 + 3] = 255;
    const TextureInitialData atlasData{pagePixels.data(), pagePixels.size(), pageExtent * 4};
    auto atlas = rhi->CreateTexture({.m_Width = pageExtent, .m_Height = pageExtent, .m_Format = Format::R8G8B8A8Unorm,
        .m_Usage = TextureUsage::ShaderResource, .m_DebugName = "Camera depth alpha tile"}, &atlasData);
    const std::array<std::uint8_t, 4> tailPixel{};
    const TextureInitialData tailData{tailPixel.data(), tailPixel.size(), 4};
    auto tail = rhi->CreateTexture({.m_Format = Format::R8G8B8A8Unorm, .m_Usage = TextureUsage::ShaderResource,
        .m_DebugName = "Camera depth transparent mip tail"}, &tailData);
    const std::array<std::uint32_t, 7> pageWords{1, 1, 64, 64, 0, 1, 1};
    const BufferInitialData pageData{pageWords.data(), sizeof(pageWords)};
    auto table = rhi->CreateBuffer({sizeof(pageWords), BufferUsage::Storage, "Camera depth page table"}, &pageData);
    auto sampler = rhi->CreateSampler({.m_Filter = SamplerFilter::Point});
    MaterialBinding mask{.m_BaseColor = {tail->GetDefaultShaderResourceView(), sampler.get()},
        .m_Flags = MaterialBindingFlags::HasAlbedoTexture, .m_AlphaCutoff = .5f, .m_bDoubleSided = true};
    mask.m_VirtualTextures[0] = {atlas->GetDefaultShaderResourceView(), table.get(), nullptr};
    const MaterialBinding opaque{.m_bDoubleSided = true};

    auto depth = rhi->CreateTexture({.m_Width = 16, .m_Height = 16, .m_Format = Format::D32Float,
        .m_Usage = TextureUsage::DepthStencil | TextureUsage::ShaderResource, .m_DebugName = "Camera depth proof"});
    auto output = rhi->CreateTexture({.m_Width = 64, .m_Height = 16, .m_Format = Format::R8G8B8A8Unorm,
        .m_Usage = TextureUsage::RenderTarget, .m_DebugName = "Camera depth proof readback"});
    const auto file = std::filesystem::path(ANT_PROGRAMMABLE_SHADER_TEST_SOURCES) / "UploadPressureDepthRead.ash";
    const auto vs = CompileShaderFile(file, "VSMain", ShaderStage::Vertex);
    const auto ps = CompileShaderFile(file, "PSMain", ShaderStage::Pixel);
    auto readDepth = rhi->CreateGraphicsPipeline({.m_VertexShader = {vs}, .m_PixelShader = {ps},
        .m_ColorFormat = Format::R8G8B8A8Unorm, .m_CullMode = CullMode::None});

    const auto capture = [&](bool cameraDepth, const MaterialBinding& material) {
        commands->Begin();
        commands->Transition({table.get(), table->GetCurrentAccess(), ResourceAccess::ShaderResource});
        commands->BeginTextureRenderPass({.m_DepthAttachment = {.m_bEnabled = true, .m_Format = Format::D32Float,
            .m_bCameraDepth = cameraDepth}, .m_DepthTarget = depth.get()});
        commands->SetMeshUniformData(MeshUniformData{});
        commands->SetMaterialBinding(material);
        commands->DrawMesh(draw);
        commands->EndTextureRenderPass();
        commands->Transition({depth.get(), ResourceAccess::DepthWrite, ResourceAccess::ShaderResource});
        commands->BeginTextureRenderPass({.m_ColorTarget = output.get()});
        const std::array bindings{ShaderBinding{.m_Name = "DepthAtlas", .m_Texture = depth.get()}};
        commands->DrawProgrammable({.m_Pipeline = readDepth.get(), .m_Bindings = bindings, .m_VertexCount = 3});
        commands->EndTextureRenderPass();
        commands->End();
        rhi->GetGraphicsQueue().Execute(*commands);
        rhi->GetGraphicsQueue().WaitForIdle();
        const auto image = ReadbackTexturePixels(*output);
        REQUIRE(image.m_Pixels.size() >= 54 * 4);
        return std::array{static_cast<int>(image.m_Pixels[10 * 4]), static_cast<int>(image.m_Pixels[53 * 4])};
    };
    const auto camera = capture(true, mask);
    const auto shadow = capture(false, opaque);
    // At texel x=4, raster depth is .25 + .5 * (4.5 / 16) + .0625, including the skin translation.
    CHECK(camera[0] == 116);
    CHECK(camera[1] == 255);
    CHECK(shadow[0] == camera[0] + 8);
    CHECK(rhi->CheckValidationErrors().HasValue());
}
