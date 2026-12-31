#include "D3D12RHI.h"
#include "Misc/Guid.h"
#include "ProjectShaderCompiler.h"
#include "RenderGraphBuilder.h"

#include <catch_amalgamated.hpp>

#include <array>
#include <chrono>
#include <fstream>
#include <thread>

using namespace Ant::RHI;
using namespace Ant::Render;

namespace
{
    std::array<std::uint8_t, 4> CenterPixel(const Ant::D3D12::D3D12TextureReadback& image)
    {
        const auto offset = image.m_Height / 2 * image.m_RowPitchInBytes + image.m_Width / 2 * 4;
        REQUIRE(image.m_Pixels.size() >= offset + 4);
        return {image.m_Pixels[offset], image.m_Pixels[offset + 1], image.m_Pixels[offset + 2], image.m_Pixels[offset + 3]};
    }

    void WriteShaderFixture(const std::filesystem::path& path, std::string_view bytes)
    {
        std::ofstream file(path, std::ios::binary);
        file.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
        file.close();
        REQUIRE(file.good());
    }
}

TEST_CASE("Compiler-free DXBC reflection reads different register spaces from memory", "[RHI][Programmable][Reflection]")
{
    const auto path = std::filesystem::path(ANT_PROGRAMMABLE_SHADER_TEST_SOURCES) / "ReflectionSpaces.ash";
    const auto bytecode = CompileShaderFile(path, "CSMain", ShaderStage::Compute);
    const auto bindings = ReflectShader({bytecode}, ShaderStage::Compute);
    REQUIRE(bindings.size() == 3);
    const auto expect = [&](std::string_view name, ShaderResourceKind kind, std::uint32_t slot,
        std::uint32_t space, std::uint32_t bytes = 0)
    {
        const auto binding = std::ranges::find(bindings, name, &ReflectedShaderBinding::m_Name);
        REQUIRE(binding != bindings.end());
        CHECK(binding->m_Kind == kind);
        CHECK(binding->m_Register == slot);
        CHECK(binding->m_Space == space);
        CHECK(binding->m_ConstantBytes == bytes);
    };
    expect("InputValues", ShaderResourceKind::RawBuffer, 7, 2);
    expect("OutputValues", ShaderResourceKind::StructuredBufferUav, 1, 4);
    expect("Settings", ShaderResourceKind::Constants, 4, 3, 32);
    CHECK_THROWS_AS(ReflectShader({bytecode}, ShaderStage::Pixel), std::invalid_argument);
    CHECK_THROWS_AS(ReflectShader({std::span(bytecode).first(bytecode.size() - 1)}, ShaderStage::Compute), std::invalid_argument);
    auto corrupt = bytecode;
    std::fill_n(corrupt.begin() + 32, 4, std::byte{0xff});
    CHECK_THROWS_AS(ReflectShader({corrupt}, ShaderStage::Compute), std::invalid_argument);
}

TEST_CASE("D3D12 startup batches deduplicate states and publish before the first draw", "[RHI][D3D12][PipelinePrecache]")
{
    auto device=Ant::D3D12::CreateD3D12Device(DeviceDesc{});
    auto commands=device->CreateCommandList();
    const MeshPipelinePrecacheDesc mesh{.m_ColorFormat=Format::R16G16B16A16Float,
        .m_DepthFormat=Format::D32Float,.m_bTextured=true};
    const MeshPipelinePrecacheDesc depth{.m_DepthFormat=Format::D32Float,.m_bCameraDepth=true};
    const std::array variants{mesh,depth,mesh,depth,MeshPipelinePrecacheDesc{}};
    constexpr auto output=Format::B8G8R8A8Unorm;
    auto initial=commands->BeginMeshPipelineBatch(variants,output);
    if(initial.valid())
    {
        // Both requests may race for the same key. Creation is coalesced.
        auto another=commands->BeginMeshPipelineBatch(variants,output);
        const auto cold=initial.get();
        const auto joined=another.valid()?another.get():commands->PrecacheMeshPipelineBatch(variants,output);
        CHECK(cold+joined==3);
    }
    else
    {
        CHECK(commands->PrecacheMeshPipelineBatch(variants,output)==3);
    }
    CHECK(commands->PrecacheMeshPipelineBatch(variants,output)==0);
    CHECK_FALSE(commands->PrecacheMeshPipeline(mesh));
    CHECK_FALSE(commands->PrecacheMeshPipeline(depth));
    CHECK_FALSE(commands->PrecacheTonemapPipeline(output));
    CHECK(commands->PrecacheMeshPipelineBatch({},Format::Unknown)==0);
    if(commands->SupportsAsyncMeshPipelinePrecache())
    {
        commands->BeginAsyncMeshPipelinePrecache();
        CHECK(commands->PrecacheMeshPipelinesAsync(91,variants,output));
        commands->EndAsyncMeshPipelinePrecache();
    }
}

TEST_CASE("Async region scene pipelines survive one owner's cancellation and hit the draw cache",
    "[RHI][D3D12][PipelinePrecache]")
{
    auto device = Ant::D3D12::CreateD3D12Device(DeviceDesc{});
    auto commands = device->CreateCommandList();
    if (!commands->SupportsAsyncMeshPipelinePrecache())
        SKIP("Async region pipeline precache was disabled by the environment");
    const std::array pipelines{
        MeshPipelinePrecacheDesc{.m_ColorFormat = Format::R16G16B16A16Float,
            .m_DepthFormat = Format::D24UnormS8Uint, .m_bSkinned = true, .m_bTextured = true},
        MeshPipelinePrecacheDesc{.m_DepthFormat = Format::D32Float, .m_bSkinned = true,
            .m_bTextured = true, .m_bAlphaMasked = true}};
    constexpr auto output = Format::B8G8R8A8Unorm;
    commands->BeginAsyncMeshPipelinePrecache();
    (void)commands->PrecacheMeshPipelinesAsync(11, pipelines, output);
    bool ready = commands->PrecacheMeshPipelinesAsync(12, pipelines, output);
    commands->EndAsyncMeshPipelinePrecache();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    do
    {
        commands->BeginAsyncMeshPipelinePrecache();
        ready = commands->PrecacheMeshPipelinesAsync(12, pipelines, output);
        commands->EndAsyncMeshPipelinePrecache();
        if (!ready) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    } while (!ready && std::chrono::steady_clock::now() < deadline);
    REQUIRE(ready);
    commands->BeginAsyncMeshPipelinePrecache();
    commands->EndAsyncMeshPipelinePrecache();
    for (const auto& pipeline : pipelines)
        CHECK_FALSE(commands->PrecacheMeshPipeline(pipeline));
    CHECK_FALSE(commands->PrecacheTonemapPipeline(output));
}

TEST_CASE("Device-local programmable pipeline reuse compares exact shader inputs and evicts safely",
    "[RHI][D3D12][Programmable][Cache]")
{
    const std::filesystem::path shaders=ANT_PROGRAMMABLE_SHADER_TEST_SOURCES;
    auto device=Ant::D3D12::CreateD3D12Device(DeviceDesc{.m_bReuseProgramPipelines=true});
    const auto histogram=CompileShaderFile(shaders/"Histogram.ash","CSMain",ShaderStage::Compute);
    const auto mip=CompileShaderFile(shaders/"Mipmap.ash","CSMain",ShaderStage::Compute);
    const auto vertex=CompileShaderFile(shaders/"InspectResults.ash","VSMain",ShaderStage::Vertex);
    const auto pixel=CompileShaderFile(shaders/"InspectResults.ash","PSMain",ShaderStage::Pixel);
    const auto initial=device->GetProgramPipelineStats();
    auto warm=device->CreateComputePipeline({.m_Shader={histogram},.m_DebugName="Changing program"});
    {
        auto temporary=histogram;
        auto again=device->CreateComputePipeline({.m_Shader={temporary},.m_DebugName="Changing program"});
        REQUIRE(warm.Get()!=again.Get());
        CHECK(again->GetBindings().size()==4);
    }
    CHECK(device->GetProgramPipelineStats().m_Hits==initial.m_Hits+1);
    auto replaced=device->CreateComputePipeline({.m_Shader={mip},.m_DebugName="Changing program"});
    CHECK(replaced->GetBindings().size()==2);
    CHECK(device->GetProgramPipelineStats().m_Misses==initial.m_Misses+2);

    GraphicsPipelineDesc raster{.m_VertexShader={vertex},.m_PixelShader={pixel},
        .m_ColorFormat=Format::R8G8B8A8Unorm,.m_CullMode=CullMode::None,.m_DebugName="Raster"};
    auto first=device->CreateGraphicsPipeline(raster);
    auto again=device->CreateGraphicsPipeline(raster);
    CHECK(first.Get()!=again.Get());
    CHECK(device->GetProgramPipelineStats().m_Hits==initial.m_Hits+2);
    raster.m_bPremultipliedAlpha=true;
    auto blended=device->CreateGraphicsPipeline(raster);
    raster.m_CullMode=CullMode::Back;
    auto culled=device->CreateGraphicsPipeline(raster);
    raster.m_ColorFormat=Format::B8G8R8A8Unorm;
    auto alternate=device->CreateGraphicsPipeline(raster);
    CHECK(device->GetProgramPipelineStats().m_Misses==initial.m_Misses+6);
    REQUIRE(blended.Get());
    REQUIRE(culled.Get());
    REQUIRE(alternate.Get());
    const auto count=device->GetProgramPipelineStats().m_Entries;
    CHECK_THROWS(device->CreateComputePipeline({.m_Shader={std::span(mip).first(8)},.m_DebugName="Changing program"}));
    CHECK(device->GetProgramPipelineStats().m_Entries==count);
    for (int i=0;i<66;++i)
    {
        auto extra=device->CreateComputePipeline({.m_Shader={mip},.m_DebugName="Entry "+std::to_string(i)});
        REQUIRE(extra);
    }
    const auto evicted=device->GetProgramPipelineStats();
    CHECK(evicted.m_Entries<=64);
    CHECK(evicted.m_KeyBytes<=8*1024*1024);
    CHECK(evicted.m_Evictions>0);
    // Previous wrappers retain their own native state and bindings.
    CHECK(warm->GetBindings().size()==4);
    CHECK(first->GetBindings().size()==again->GetBindings().size());
    auto restored=device->CreateComputePipeline({.m_Shader={histogram},.m_DebugName="Changing program"});
    CHECK(restored->GetBindings().size()==4);
    CHECK(device->GetProgramPipelineStats().m_Misses==evicted.m_Misses+1);
    auto other=Ant::D3D12::CreateD3D12Device(DeviceDesc{});
    auto uncached=other->CreateComputePipeline({.m_Shader={histogram},.m_DebugName="Changing program"});
    CHECK(uncached->GetBindings().size()==4);
    CHECK(other->GetProgramPipelineStats().m_Entries==0);
}

TEST_CASE("D3D12 project compute writes histogram and mip views consumed by a programmable indirect raster pass",
    "[RHI][D3D12][Programmable][Readback]")
{
    const std::filesystem::path shaders = ANT_PROGRAMMABLE_SHADER_TEST_SOURCES;
    auto device = Ant::D3D12::CreateD3D12Device(DeviceDesc{});
    const auto histogram = CompileShaderFile(shaders / "Histogram.ash", "CSMain", ShaderStage::Compute);
    const auto mip = CompileShaderFile(shaders / "Mipmap.ash", "CSMain", ShaderStage::Compute);
    const auto vertex = CompileShaderFile(shaders / "InspectResults.ash", "VSMain", ShaderStage::Vertex);
    const auto pixel = CompileShaderFile(shaders / "InspectResults.ash", "PSMain", ShaderStage::Pixel);
    auto histogramPipeline = device->CreateComputePipeline({.m_Shader = {histogram}, .m_DebugName = "Project Histogram"});
    auto mipPipeline = device->CreateComputePipeline({.m_Shader = {mip}, .m_DebugName = "Project Mips"});
    auto rasterPipeline = device->CreateGraphicsPipeline({.m_VertexShader = {vertex}, .m_PixelShader = {pixel},
        .m_ColorFormat = Format::R8G8B8A8Unorm, .m_CullMode = CullMode::None, .m_DebugName = "Project Raster Output"});
    REQUIRE(histogramPipeline->GetBindings().size() == 4);
    REQUIRE(mipPipeline->GetBindings().size() == 2);

    const std::array<std::uint32_t, 16> values{0, 0, 0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, 2, 2};
    const BufferInitialData initialValues{values.data(), sizeof(values)};
    auto input = device->CreateBuffer({sizeof(values), BufferUsage::Storage, "HistogramValues"}, &initialValues);
    auto readback = device->CreateBuffer({16, BufferUsage::HostRead, "HistogramReadback"});
    std::array<std::uint8_t, 64> texels{};
    for (std::size_t index = 0; index < 16; ++index)
    {
        texels[index * 4] = (index % 2) ? 200 : 0;
        texels[index * 4 + 1] = static_cast<std::uint8_t>((index % 4) * 64);
        texels[index * 4 + 2] = 192;
        texels[index * 4 + 3] = 255;
    }
    const std::array<std::uint8_t, 16> zeroMip{};
    const std::array levels{TextureSubresourceData{texels.data(), texels.size(), 16},
        TextureSubresourceData{zeroMip.data(), zeroMip.size(), 8}, TextureSubresourceData{zeroMip.data(), 4, 4}};
    const TextureInitialData initialMip{.m_Subresources = levels};
    auto texture = device->CreateTexture({.m_Width = 4, .m_Height = 4, .m_Format = Format::R8G8B8A8Unorm,
        .m_Usage = TextureUsage::ShaderResource | TextureUsage::UnorderedAccess, .m_DebugName = "MipmapTexture", .m_MipLevels = 3}, &initialMip);
    auto target = device->CreateTexture({.m_Width = 8, .m_Height = 8, .m_Format = Format::R8G8B8A8Unorm,
        .m_Usage = TextureUsage::RenderTarget, .m_DebugName = "RasterOutput"});

    RenderGraphBuilder graph("ProgrammableProjectPasses");
    const auto valuesHandle = graph.ImportBuffer({.m_Buffer = input.get(), .m_UploadDependency = input->GetUploadDependency()});
    const auto readbackHandle = graph.ImportBuffer({.m_Buffer = readback.get()});
    const auto mipHandle = graph.ImportTexture({.m_Texture = texture.get(), .m_FinalAccess = ResourceAccess::ShaderResource,
        .m_UploadDependency = texture->GetUploadDependency()});
    const auto rasterTarget = graph.ImportTexture({.m_Texture = target.get()});
    const auto bins = graph.CreateBuffer({16, BufferUsage::Storage, "HistogramBins"});
    const auto draws = graph.CreateBuffer({16, BufferUsage::Storage, "ProjectDrawArguments"});
    graph.AddComputePass({.m_Name = "Clear Histogram", .m_WriteBuffers = {bins}}, [=](auto& commands)
    {
        commands.DispatchFillUint32(bins, 0, 4);
    });
    graph.AddComputePass({.m_Name = "Record Histogram", .m_BufferUses = {
        {valuesHandle, ResourceAccess::ShaderResource}, {bins, ResourceAccess::UnorderedAccess, {}, true},
        {draws, ResourceAccess::UnorderedAccess}}}, [&](auto& commands)
    {
        const std::uint32_t count = static_cast<std::uint32_t>(values.size());
        const std::array bindings{
            RenderGraphShaderBinding{.m_Name = "Values", .m_Buffer = valuesHandle},
            RenderGraphShaderBinding{.m_Name = "Histogram", .m_Buffer = bins},
            RenderGraphShaderBinding{.m_Name = "DrawArguments", .m_Buffer = draws},
            RenderGraphShaderBinding{.m_Name = "HistogramConstants", .m_Constants = std::as_bytes(std::span(&count, 1))},
        };
        commands.DispatchProgrammable(*histogramPipeline, bindings, 1);
    });
    for (std::uint32_t level = 1; level <= 2; ++level)
        graph.AddComputePass({.m_Name = "Build Mip " + std::to_string(level), .m_TextureUses = {
            {mipHandle, ResourceAccess::ShaderResource, {level - 1, 1}},
            {mipHandle, ResourceAccess::UnorderedAccess, {level, 1}}}}, [&, level](auto& commands)
        {
            const std::array bindings{
                RenderGraphShaderBinding{.m_Name = "SourceMip", .m_Texture = mipHandle, .m_TextureRange = {level - 1, 1}},
                RenderGraphShaderBinding{.m_Name = "DestinationMip", .m_Texture = mipHandle, .m_TextureRange = {level, 1}},
            };
            commands.DispatchProgrammable(*mipPipeline, bindings, 1);
        });
    graph.AddRasterPass({.m_Name = "Inspect GPU Results", .m_ColorTarget = rasterTarget,
        .m_TextureUses = {{mipHandle, ResourceAccess::ShaderResource, {2, 1}}},
        .m_BufferUses = {{bins, ResourceAccess::ShaderResource, {0, 8}}, {draws, ResourceAccess::IndirectArgument}}}, [&](auto& commands)
    {
        const std::array bindings{
            RenderGraphShaderBinding{.m_Name = "ReducedImage", .m_Texture = mipHandle, .m_TextureRange = {2, 1}},
            RenderGraphShaderBinding{.m_Name = "ReadHistogram", .m_Buffer = bins, .m_BufferRange = {0, 8}},
        };
        commands.DrawProgrammable({.m_Pipeline = rasterPipeline.get(), .m_Bindings = bindings, .m_IndirectArguments = draws});
    });
    graph.AddBufferCopyPass({.m_Name = "Read GPU Bins", .m_Source = bins, .m_Destination = readbackHandle, .m_SizeInBytes = 16});
    CHECK(graph.Dump().find("Build Mip 2 compute after=Build Mip 1") != std::string::npos);
    auto commands = device->CreateCommandList();
    commands->Begin();
    graph.Execute(*device, *commands);
    commands->End();
    rasterPipeline.reset();
    mipPipeline.reset();
    histogramPipeline.reset();
    const auto fence = device->GetGraphicsQueue().Execute(*commands);
    device->GetGraphicsQueue().WaitForIdle();

    std::array<std::uint32_t, 4> counts{};
    REQUIRE(readback->ReadBytes(fence, 0, std::as_writable_bytes(std::span(counts))));
    CHECK(counts == std::array<std::uint32_t, 4>{3, 5, 8, 0});
    CHECK(CenterPixel(Ant::D3D12::ReadbackTexturePixels(*target)) == std::array<std::uint8_t, 4>{100, 96, 192, 255});
    CHECK(device->CheckValidationErrors().HasValue());
}

TEST_CASE("Project shader packs recompile affected includes and keep last good output on compilation failure",
    "[RHI][ProjectShaders][Cache]")
{
    const auto root = std::filesystem::path(ANT_SHADER_ARTIFACT_TEST_DIR) / ("project-" + Ant::Guid::NewGuid().ToString());
    const auto source = root / "Shaders";
    const auto cache = root / "Cache";
    const auto stage = root / "Stage";
    std::filesystem::create_directories(source);
    WriteShaderFixture(source / ProjectShaderManifest, R"({"version":1,"stages":[
        {"name":"OverlayVS","stage":"vertex","source":"Vertex.ash","entry":"VSMain"},
        {"name":"OverlayPS","stage":"pixel","source":"Pixel.ash","entry":"PSMain"}],
        "raster":[{"name":"Overlay","vertex":"OverlayVS","pixel":"OverlayPS"}]})");
    WriteShaderFixture(source / "Vertex.ash", "float4 VSMain(uint i:SV_VertexID):SV_Position { return float4(float(i),0,0,1); }");
    WriteShaderFixture(source / "Pixel.ash", "#include \"Tint.ash\"\nfloat4 PSMain():SV_Target { return float4(TINT,0,0,1); }");
    WriteShaderFixture(source / "Tint.ash", "#define TINT 0.5f\n");
    const auto firstStatus = BuildProjectShaderPack(root, cache, stage);
    INFO(firstStatus.GetError());
    REQUIRE(firstStatus.HasValue());
    const auto first = LoadProjectShaderPack(stage);
    REQUIRE(first.m_RasterPasses.size() == 1);
    WriteShaderFixture(source / "Tint.ash", "#define TINT 0.75f\n");
    REQUIRE(BuildProjectShaderPack(root, cache, stage).HasValue());
    const auto edited = LoadProjectShaderPack(stage);
    CHECK(edited.m_ManifestHash != first.m_ManifestHash);
    CHECK(edited.FindStage("OverlayVS").m_Bytecode == first.FindStage("OverlayVS").m_Bytecode);
    CHECK(edited.FindStage("OverlayPS").m_Bytecode != first.FindStage("OverlayPS").m_Bytecode);
    WriteShaderFixture(source / "Tint.ash", "#define TINT undeclared_symbol\n");
    CHECK_FALSE(BuildProjectShaderPack(root, cache, stage).HasValue());
    CHECK(LoadProjectShaderPack(stage).m_ManifestHash == edited.m_ManifestHash);
    CHECK(LoadProjectShaderPack(cache).m_ManifestHash == edited.m_ManifestHash);
}

TEST_CASE("A project raster pack rejects incompatible compiled signatures before publication",
    "[RHI][ProjectShaders][Linkage]")
{
    const auto root = std::filesystem::path(ANT_SHADER_ARTIFACT_TEST_DIR) / ("linkage-" + Ant::Guid::NewGuid().ToString());
    const auto source = root / "Shaders";
    const auto cache = root / "Cache";
    const auto stage = root / "Stage";
    std::filesystem::create_directories(source);
    WriteShaderFixture(source / ProjectShaderManifest, R"({"version":1,"stages":[
        {"name":"ScreenVS","stage":"vertex","source":"Vertex.ash","entry":"VSMain"},
        {"name":"ScreenPS","stage":"pixel","source":"Pixel.ash","entry":"PSMain"}],
        "raster":[{"name":"Screen","vertex":"ScreenVS","pixel":"ScreenPS"}]})");
    WriteShaderFixture(source / "Vertex.ash", R"(
        struct Varyings { float4 Position : SV_Position; float2 UV : TEXCOORD0; };
        Varyings VSMain(uint id : SV_VertexID) {
            Varyings output;
            output.UV = float2((id << 1) & 2, id & 2);
            output.Position = float4(output.UV * 2.0f - 1.0f, 0, 1);
            return output;
        })");
    WriteShaderFixture(source / "Pixel.ash", R"(
        struct Varyings { float4 Position : SV_Position; float2 UV : TEXCOORD0; };
        float4 PSMain(Varyings input, uint primitive : SV_PrimitiveID, bool front : SV_IsFrontFace) : SV_Target {
            return float4(input.UV, front ? float(primitive & 1) : 1.0f, 1.0f);
        })");
    const auto valid = BuildProjectShaderPack(root, cache, stage);
    INFO(valid.GetError());
    REQUIRE(valid.HasValue());
    const auto original = LoadProjectShaderPack(stage);

    std::string_view incompatibleShader;
    std::string_view problem;
    SECTION("same semantic in different hardware registers")
    {
        incompatibleShader = "float4 PSMain(float2 uv:TEXCOORD0):SV_Target { return float4(uv,0,1); }";
        problem = "TEXCOORD0 uses register 0, but VS output uses register 1";
    }
    SECTION("semantic index has no producer")
    {
        incompatibleShader = "float4 PSMain(float4 p:SV_Position, float2 uv:TEXCOORD1):SV_Target { return float4(uv,0,1); }";
        problem = "TEXCOORD1 has no matching VS output";
    }
    SECTION("component mask exceeds the vertex output")
    {
        incompatibleShader = "float4 PSMain(float4 p:SV_Position, float3 uv:TEXCOORD0):SV_Target { return float4(uv,1); }";
        problem = "TEXCOORD0 requires component mask 7, but VS output has mask 3";
    }
    SECTION("component type differs from the vertex output")
    {
        incompatibleShader = "float4 PSMain(float4 p:SV_Position, nointerpolation uint2 uv:TEXCOORD0):SV_Target { return float4(uv,0,1); }";
        problem = "TEXCOORD0 uses uint32, but VS output uses float32";
    }
    REQUIRE_FALSE(incompatibleShader.empty());
    WriteShaderFixture(source / "Pixel.ash", incompatibleShader);
    REQUIRE_NOTHROW(static_cast<void>(CompileShaderFile(source / "Pixel.ash", "PSMain", ShaderStage::Pixel)));
    const auto rejected = BuildProjectShaderPack(root, cache, stage);
    REQUIRE_FALSE(rejected.HasValue());
    INFO(rejected.GetError());
    CHECK(rejected.GetError().find("Project raster pass 'Screen' linking VS 'ScreenVS' to PS 'ScreenPS'") != std::string::npos);
    CHECK(rejected.GetError().find(problem) != std::string::npos);
    CHECK(LoadProjectShaderPack(cache).m_ManifestHash == original.m_ManifestHash);
    CHECK(LoadProjectShaderPack(stage).m_ManifestHash == original.m_ManifestHash);
    CHECK(LoadProjectShaderPack(stage).FindStage("ScreenPS").m_Bytecode == original.FindStage("ScreenPS").m_Bytecode);
}

TEST_CASE("D3D12 RenderGraph transient pool reuses completed and abandoned leases and rejects live pressure",
    "[RHI][D3D12][Programmable][TransientPool]")
{
    auto device = Ant::D3D12::CreateD3D12Device(DeviceDesc{});
    const BufferDesc scratch{256, BufferUsage::Storage, "PoolFixture"};
    const auto bytes = device->GetAllocationBytes(scratch);
    REQUIRE(bytes > 0);
    RenderGraphTransientPool pool(bytes, 1);
    auto commands = device->CreateCommandList();
    const auto record = [&](bool twoResources)
    {
        RenderGraphBuilder graph("PoolUsageFixture", &pool);
        const auto addFill = [&](std::string name)
        {
            const auto output = graph.CreateBuffer(scratch);
            graph.AddComputePass({.m_Name = std::move(name), .m_WriteBuffers = {output}}, [=](auto& encoder)
            {
                encoder.DispatchFillUint32(output, 0x12345678u, 64);
            });
        };
        addFill("First transit");
        if (twoResources) addFill("Second transit in the same unsubmitted command list");
        graph.Execute(*device, *commands);
    };
    commands->Begin();
    REQUIRE_THROWS(record(true));
    commands->Abandon();
    CHECK(pool.GetUsage().m_BudgetRejections == 1);
    CHECK(pool.GetUsage().m_Allocations == 1);
    commands->Begin();
    REQUIRE_NOTHROW(record(false));
    CHECK(pool.GetUsage().m_Reuses == 1);
    commands->End();
    device->GetGraphicsQueue().Execute(*commands);
    device->GetGraphicsQueue().WaitForIdle();
    commands->Begin();
    REQUIRE_NOTHROW(record(false));
    CHECK(pool.GetUsage().m_Reuses == 2);
    CHECK(pool.GetUsage().m_ReservedBytes == bytes);
    CHECK(pool.GetUsage().m_PeakReservedBytes == bytes);
    commands->Abandon();
}

TEST_CASE("Programmable graph diagnoses a conflicting mip and an unwritten buffer interval",
    "[RHI][Programmable][RenderGraph]")
{
    RenderGraphBuilder graph("Ranged Graph Errors");
    const auto texture = graph.CreateTexture({.m_Width = 8, .m_Height = 8, .m_Format = Format::R8G8B8A8Unorm,
        .m_Usage = TextureUsage::ShaderResource | TextureUsage::UnorderedAccess,
        .m_DebugName = "ConflictTexture", .m_MipLevels = 4});
    CHECK_THROWS_WITH(graph.AddComputePass({.m_Name = "Overlap", .m_TextureUses = {
        {texture, ResourceAccess::ShaderResource, {0, 2}}, {texture, ResourceAccess::UnorderedAccess, {1, 1}}}}, [](auto&) {}),
        Catch::Matchers::ContainsSubstring("Overlap has conflicting access to ConflictTexture range [1, 2)"));
    const auto buffer = graph.CreateBuffer({32, BufferUsage::Storage, "PartialBytes"});
    graph.AddComputePass({.m_Name = "Write Lower", .m_BufferUses = {{buffer, ResourceAccess::UnorderedAccess, {0, 8}}}}, [](auto&) {});
    graph.AddComputePass({.m_Name = "Read Upper", .m_BufferUses = {{buffer, ResourceAccess::ShaderResource, {8, 8}}}}, [](auto&) {});
    CHECK_THROWS_WITH(graph.Dump(), Catch::Matchers::ContainsSubstring("Read Upper missing producer for PartialBytes range [8, 16)"));
}
