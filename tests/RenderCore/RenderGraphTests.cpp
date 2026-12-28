#include "RenderGraphBuilder.h"
#include "NullRHI.h"
#include "RHIBackend.h"
#include "Serialization/Json.h"

#include <catch_amalgamated.hpp>

#include <array>
#include <deque>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

#if defined(_MSC_VER) && defined(_DEBUG)
#include <crtdbg.h>
#endif

namespace
{
    struct Event
    {
        std::string m_Name;
        Ant::RHI::ResourceAccess m_Before = Ant::RHI::ResourceAccess::Unknown;
        Ant::RHI::ResourceAccess m_After = Ant::RHI::ResourceAccess::Unknown;
        Ant::RHI::TextureSubresourceRange m_Mips;
    };

    class TestTexture final : public Ant::RHI::IRHITexture
    {
    public:
        explicit TestTexture(Ant::RHI::TextureDesc desc)
            : m_Desc(std::move(desc))
        {
        }

        const Ant::RHI::TextureDesc& GetDesc() const noexcept override { return m_Desc; }
        Ant::RHI::ResourceAccess GetCurrentAccess() const noexcept override { return m_Access; }
        void SetCurrentAccess(Ant::RHI::ResourceAccess access) noexcept override { m_Access = access; }
        const Ant::RHI::IRHIShaderResourceView* GetDefaultShaderResourceView() const noexcept override
        {
            return nullptr;
        }

    private:
        Ant::RHI::TextureDesc m_Desc;
        Ant::RHI::ResourceAccess m_Access = Ant::RHI::ResourceAccess::Unknown;
    };

    class TestSwapChain final : public Ant::RHI::IRHISwapChain
    {
    public:
        std::uint32_t GetCurrentBackBufferIndex() const override { return 0; }
        void Resize(std::uint32_t, std::uint32_t) override {}
        void Present(bool) override {}
    };

    class RecordingCommandList : public Ant::RHI::IRHICommandList
    {
    public:
        explicit RecordingCommandList(std::vector<Event>& events)
            : m_Events(events)
        {
        }

        void Begin() override {}
        void Transition(const Ant::RHI::ResourceTransitionDesc& desc) override
        {
            m_Events.push_back(Event{
                .m_Name = "Transition",
                .m_Before = desc.m_Before,
                .m_After = desc.m_After,
                .m_Mips = desc.m_TextureRange,
            });
        }
        void BeginSwapChainRenderPass(
            Ant::RHI::IRHISwapChain&,
            const Ant::RHI::SwapChainRenderPassDesc&) override
        {
            m_Events.push_back(Event{.m_Name = "BeginSwapChain"});
        }
        void EndSwapChainRenderPass(Ant::RHI::IRHISwapChain&) override
        {
            m_Events.push_back(Event{.m_Name = "EndSwapChain"});
        }
        void BeginTextureRenderPass(const Ant::RHI::TextureRenderPassDesc&) override
        {
            m_Events.push_back(Event{.m_Name = "BeginTexture"});
        }
        void EndTextureRenderPass() override
        {
            m_Events.push_back(Event{.m_Name = "EndTexture"});
        }
        void SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants&) override {}
        void SetMeshUniformData(const Ant::RHI::MeshUniformData&) override {}
        void SetMaterialBinding(const Ant::RHI::MaterialBinding&) override {}
        void DrawMesh(const Ant::RHI::DrawMeshDesc&) override {}
        void End() override {}

    private:
        std::vector<Event>& m_Events;
    };

    class RestoringCommandList final : public RecordingCommandList
    {
    public:
        using RecordingCommandList::RecordingCommandList;
        void Transition(const Ant::RHI::ResourceTransitionDesc& desc) override
        {
            REQUIRE(desc.m_Before == desc.m_Resource->GetCurrentAccess());
            desc.m_Resource->SetCurrentAccess(desc.m_After);
            RecordingCommandList::Transition(desc);
        }
        void BeginTextureRenderPass(const Ant::RHI::TextureRenderPassDesc& desc) override
        {
            m_Target = desc.m_ColorTarget;
            RecordingCommandList::BeginTextureRenderPass(desc);
        }
        void EndTextureRenderPass() override
        {
            m_Target->SetCurrentAccess(Ant::RHI::ResourceAccess::ShaderResource);
            RecordingCommandList::EndTextureRenderPass();
        }

    private:
        Ant::RHI::IRHITexture* m_Target = nullptr;
    };
}

#if defined(_MSC_VER) && defined(_DEBUG)
TEST_CASE("RenderGraph imports release fallback and explicit resource names",
          "[RenderCore][RenderGraph][Memory]")
{
    using namespace Ant::Render;
    using namespace Ant::RHI;
    Ant::NullRHI::RegisterNullBackend();
    auto device = CreateDevice(DeviceDesc{.m_Backend = RHIBackendType::Null});
    constexpr std::array fallbackNames{std::string_view("Short"),
                                      std::string_view("Persistent fallback resource name longer than SSO")};
    constexpr std::array importNames{std::string_view{}, std::string_view("Alias"),
                                    std::string_view("Explicit import resource name longer than SSO")};

    for (const auto fallback : fallbackNames)
    {
        TestTexture texture({.m_Usage = TextureUsage::RenderTarget, .m_DebugName = std::string(fallback)});
        auto buffer = device->CreateBuffer({.m_SizeInBytes = 64, .m_Usage = BufferUsage::Vertex,
                                            .m_DebugName = std::string(fallback)});
        TestSwapChain swapChain;
        for (const auto name : importNames)
        {
            CAPTURE(fallback, name);
            const auto import = [&]() {
                RenderGraphBuilder graph("NameOwnership");
                (void)graph.ImportTexture({.m_Name = std::string(name), .m_Texture = &texture});
                (void)graph.ImportBuffer({.m_Name = std::string(name), .m_Buffer = buffer.Get()});
                (void)graph.ImportSwapChain({.m_Name = std::string(name), .m_SwapChain = &swapChain});
            };
            import();
            _CrtMemState before{}, after{};
            _CrtMemCheckpoint(&before);
            for (unsigned iteration = 0; iteration < 32; ++iteration)
                import();
            _CrtMemCheckpoint(&after);
            CHECK(after.lCounts[_NORMAL_BLOCK] == before.lCounts[_NORMAL_BLOCK]);
            CHECK(after.lSizes[_NORMAL_BLOCK] == before.lSizes[_NORMAL_BLOCK]);
        }
    }
}
#endif

TEST_CASE("RenderGraph executes linear raster passes with explicit texture transitions", "[RenderCore][RenderGraph]")
{
    std::vector<Event> events;
    RecordingCommandList commandList(events);
    TestSwapChain swapChain;
    TestTexture viewportTexture(Ant::RHI::TextureDesc{
        .m_Width = 640,
        .m_Height = 360,
        .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
        .m_Usage = Ant::RHI::TextureUsage::RenderTarget | Ant::RHI::TextureUsage::ShaderResource,
        .m_DebugName = "ViewportTexture",
    });

    Ant::Render::RenderGraphBuilder graph("EditorFrame");
    const Ant::Render::RenderGraphTextureHandle viewport =
        graph.ImportTexture(Ant::Render::RenderGraphTextureImportDesc{
            .m_Name = "EditorViewport",
            .m_Texture = &viewportTexture,
            .m_InitialAccess = Ant::RHI::ResourceAccess::ShaderResource,
            .m_FinalAccess = Ant::RHI::ResourceAccess::ShaderResource,
        });
    const Ant::Render::RenderGraphSwapChainHandle backBuffer =
        graph.ImportSwapChain(Ant::Render::RenderGraphSwapChainImportDesc{
            .m_Name = "BackBuffer",
            .m_SwapChain = &swapChain,
        });

    Ant::Render::RenderGraphRasterPassDesc scenePass;
    scenePass.m_Name = "EditorScene";
    scenePass.m_ColorTarget = viewport;
    graph.AddRasterPass(
        scenePass,
        [&](Ant::Render::RenderGraphRasterEncoder&)
        {
            events.push_back(Event{.m_Name = "DrawScene"});
        });

    Ant::Render::RenderGraphRasterPassDesc uiPass;
    uiPass.m_Name = "SwapChainDebugUI";
    uiPass.m_SwapChainTarget = backBuffer;
    uiPass.m_ReadTextures.push_back(viewport);
    graph.AddRasterPass(
        uiPass,
        [&](Ant::Render::RenderGraphRasterEncoder&)
        {
            events.push_back(Event{.m_Name = "DrawDebugUI"});
        });

    graph.Execute(commandList);

    REQUIRE(events.size() == 8);
    CHECK(events[0].m_Name == "Transition");
    CHECK(events[0].m_Before == Ant::RHI::ResourceAccess::ShaderResource);
    CHECK(events[0].m_After == Ant::RHI::ResourceAccess::RenderTarget);
    CHECK(events[1].m_Name == "BeginTexture");
    CHECK(events[2].m_Name == "DrawScene");
    CHECK(events[3].m_Name == "EndTexture");
    CHECK(events[4].m_Name == "Transition");
    CHECK(events[4].m_Before == Ant::RHI::ResourceAccess::RenderTarget);
    CHECK(events[4].m_After == Ant::RHI::ResourceAccess::ShaderResource);
    CHECK(events[5].m_Name == "BeginSwapChain");
    CHECK(events[6].m_Name == "DrawDebugUI");
    CHECK(events[7].m_Name == "EndSwapChain");
}

TEST_CASE("RenderGraph keeps all disjoint ranges in large passes and scopes trace ownership to one epoch",
    "[RenderCore][RenderGraph]")
{
    using namespace Ant::Render;
    using namespace Ant::RHI;
    std::deque<TestTexture> textures;
    std::vector<Event> events;
    std::vector<RenderCpuEvent> timings;
    RecordingCommandList commands(events);
    RenderGraphBuilder graph("Indexed ranges");
    graph.SetCpuTrace(&timings);
    RenderGraphComputePassDesc pass{.m_Name = "Large"};
    std::vector<RenderGraphTextureHandle> handles;
    for (int index = 0; index != 57; ++index)
    {
        auto& texture = textures.emplace_back(TextureDesc{.m_Width = 4, .m_Height = 4,
            .m_Format = Format::R8G8B8A8Unorm, .m_Usage = TextureUsage::ShaderResource | TextureUsage::UnorderedAccess,
            .m_MipLevels = 3});
        const auto handle = graph.ImportTexture({.m_Texture = &texture, .m_InitialAccess = ResourceAccess::ShaderResource,
            .m_FinalAccess = ResourceAccess::ShaderResource});
        handles.push_back(handle);
        pass.m_TextureUses.push_back({handle, ResourceAccess::UnorderedAccess, {1, 1}});
    }
    for (const auto handle : handles)
        pass.m_TextureUses.push_back({handle, ResourceAccess::ShaderResource, {0, 1}});
    const auto record = [](RenderGraphComputeEncoder&) {};
    for (const auto handle : {handles.front(), handles.back()})
    {
        auto conflict = pass;
        conflict.m_TextureUses.push_back({handle, ResourceAccess::ShaderResource, {1, 2}});
        CHECK_THROWS_AS(graph.AddComputePass(conflict, record), std::invalid_argument);
    }
    graph.AddComputePass(pass, record);
    graph.Execute(commands);
    CHECK(events.size() == 2 * handles.size());
    REQUIRE(timings.size() == 2);
    CHECK(timings[0].m_Name == "Graph.CompileAndPlace");
    CHECK(timings[1].m_Name == "Record.Large");
    CHECK(timings[1].m_End >= timings[1].m_Begin);
    graph.Reset();
    graph.Trace("After reset").End();
    CHECK(timings.size() == 2);
}

TEST_CASE("RenderGraph tracks individual mip transitions when the command recorder does not publish backend access",
    "[RenderCore][RenderGraph]")
{
    using namespace Ant::Render;
    using namespace Ant::RHI;
    std::vector<Event> events;
    RecordingCommandList commands(events);
    TestTexture texture({.m_Width = 4, .m_Height = 4, .m_Format = Format::R8G8B8A8Unorm,
        .m_Usage = TextureUsage::ShaderResource | TextureUsage::UnorderedAccess, .m_MipLevels = 3});
    RenderGraphBuilder graph("Reported mip access");
    const auto handle = graph.ImportTexture({.m_Texture = &texture, .m_InitialAccess = ResourceAccess::ShaderResource,
        .m_FinalAccess = ResourceAccess::ShaderResource});
    graph.AddComputePass({.m_Name = "Write mip one", .m_TextureUses = {{handle, ResourceAccess::UnorderedAccess, {1, 1}}}},
        [](RenderGraphComputeEncoder&) {});
    graph.AddComputePass({.m_Name = "Write mip two", .m_TextureUses = {{handle, ResourceAccess::UnorderedAccess, {2, 1}}}},
        [](RenderGraphComputeEncoder&) {});
    graph.AddComputePass({.m_Name = "Read mip one", .m_TextureUses = {{handle, ResourceAccess::ShaderResource, {1, 1}}}},
        [](RenderGraphComputeEncoder&) {});
    graph.Execute(commands);

    REQUIRE(events.size() == 4);
    for (std::size_t index = 0; index < events.size(); ++index)
    {
        const auto& event = events[index];
        CHECK(event.m_Name == "Transition");
        CHECK(event.m_Mips.m_FirstMip == index % 2 + 1);
        CHECK(event.m_Mips.m_MipCount == 1);
        CHECK(event.m_Before == (index < 2 ? ResourceAccess::ShaderResource : ResourceAccess::UnorderedAccess));
        CHECK(event.m_After == (index < 2 ? ResourceAccess::UnorderedAccess : ResourceAccess::ShaderResource));
    }
}

TEST_CASE("RenderGraph validates pass targets and handle usage", "[RenderCore][RenderGraph]")
{
    TestSwapChain swapChain;
    std::vector<Event> events;
    RecordingCommandList commandList(events);

    Ant::Render::RenderGraphBuilder graph("InvalidFrame");
    TestTexture texture(Ant::RHI::TextureDesc{
        .m_Width = 32,
        .m_Height = 32,
        .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
        .m_Usage = Ant::RHI::TextureUsage::RenderTarget,
        .m_DebugName = "ColorTarget",
    });
    const Ant::Render::RenderGraphTextureHandle colorTarget =
        graph.ImportTexture(Ant::Render::RenderGraphTextureImportDesc{
            .m_Name = "ColorTarget",
            .m_Texture = &texture,
        });
    const Ant::Render::RenderGraphSwapChainHandle backBuffer =
        graph.ImportSwapChain(Ant::Render::RenderGraphSwapChainImportDesc{
            .m_Name = "BackBuffer",
            .m_SwapChain = &swapChain,
        });

    Ant::Render::RenderGraphRasterPassDesc missingTarget;
    missingTarget.m_Name = "MissingTarget";
    CHECK_THROWS_AS(graph.AddRasterPass(missingTarget, [](Ant::Render::RenderGraphRasterEncoder&) {}), std::invalid_argument);

    Ant::Render::RenderGraphRasterPassDesc duplicateTargets;
    duplicateTargets.m_Name = "DuplicateTargets";
    duplicateTargets.m_SwapChainTarget = backBuffer;
    duplicateTargets.m_ColorTarget = colorTarget;
    CHECK_THROWS_AS(graph.AddRasterPass(duplicateTargets, [](Ant::Render::RenderGraphRasterEncoder&) {}), std::invalid_argument);

    Ant::Render::RenderGraphRasterPassDesc unsupportedRead;
    unsupportedRead.m_Name = "ReadUnsampled";
    unsupportedRead.m_SwapChainTarget = backBuffer;
    unsupportedRead.m_ReadTextures = {colorTarget};
    CHECK_THROWS_AS(graph.AddRasterPass(unsupportedRead, [](Ant::Render::RenderGraphRasterEncoder&) {}), std::invalid_argument);
}

TEST_CASE("RenderGraph reconciles backend attachment transitions and rejects feedback through an alias",
    "[RenderCore][RenderGraph]")
{
    using Ant::RHI::ResourceAccess;
    TestTexture texture(Ant::RHI::TextureDesc{
        .m_Width = 8,
        .m_Height = 8,
        .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
        .m_Usage = Ant::RHI::TextureUsage::RenderTarget | Ant::RHI::TextureUsage::ShaderResource,
    });
    texture.SetCurrentAccess(ResourceAccess::ShaderResource);
    Ant::Render::RenderGraphBuilder graph("Offscreen");
    const auto color = graph.ImportTexture({
        .m_Texture = &texture,
        .m_FinalAccess = ResourceAccess::RenderTarget,
    });
    const auto alias = graph.ImportTexture({.m_Texture = &texture});
    Ant::Render::RenderGraphRasterPassDesc pass;
    pass.m_Name = "Scene";
    pass.m_ColorTarget = color;
    pass.m_ReadTextures = {alias};
    CHECK_THROWS_AS(graph.AddRasterPass(pass, [](auto&) {}), std::invalid_argument);
    pass.m_ReadTextures.clear();

    bool fail = true;
    graph.AddRasterPass(pass, [&](auto&) {
        if (fail)
        {
            throw std::runtime_error("injected draw failure");
        }
    });
    std::vector<Event> events;
    RestoringCommandList commands(events);
    REQUIRE_THROWS_AS(graph.Execute(commands), std::runtime_error);
    REQUIRE(texture.GetCurrentAccess() == ResourceAccess::ShaderResource);
    fail = false;
    graph.Execute(commands);
    CHECK(texture.GetCurrentAccess() == ResourceAccess::RenderTarget);
    REQUIRE_FALSE(events.empty());
    CHECK(events.back().m_Name == "Transition");
    CHECK(events.back().m_Before == ResourceAccess::ShaderResource);
    CHECK(events.back().m_After == ResourceAccess::RenderTarget);
}

TEST_CASE("RenderGraph rejects recursive execution", "[RenderCore][RenderGraph]")
{
    TestSwapChain swapChain;
    std::vector<Event> events;
    RecordingCommandList commandList(events);

    Ant::Render::RenderGraphBuilder graph("RecursiveFrame");
    const Ant::Render::RenderGraphSwapChainHandle backBuffer =
        graph.ImportSwapChain(Ant::Render::RenderGraphSwapChainImportDesc{
            .m_Name = "BackBuffer",
            .m_SwapChain = &swapChain,
        });

    Ant::Render::RenderGraphRasterPassDesc pass;
    pass.m_Name = "RecursivePass";
    pass.m_SwapChainTarget = backBuffer;
    graph.AddRasterPass(
        pass,
        [&](Ant::Render::RenderGraphRasterEncoder&)
        {
            graph.Execute(commandList);
        });

    CHECK_THROWS_AS(graph.Execute(commandList), std::logic_error);
}

TEST_CASE("RenderGraph ends active render passes when execution throws", "[RenderCore][RenderGraph]")
{
    TestTexture texture(Ant::RHI::TextureDesc{
        .m_Width = 32,
        .m_Height = 32,
        .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
        .m_Usage = Ant::RHI::TextureUsage::RenderTarget,
        .m_DebugName = "ThrowingTextureTarget",
    });

    std::vector<Event> textureEvents;
    RecordingCommandList textureCommandList(textureEvents);
    Ant::Render::RenderGraphBuilder textureGraph("ThrowingTextureFrame");
    const Ant::Render::RenderGraphTextureHandle colorTarget =
        textureGraph.ImportTexture(Ant::Render::RenderGraphTextureImportDesc{
            .m_Name = "ColorTarget",
            .m_Texture = &texture,
        });
    Ant::Render::RenderGraphRasterPassDesc texturePass;
    texturePass.m_Name = "ThrowingTexturePass";
    texturePass.m_ColorTarget = colorTarget;
    textureGraph.AddRasterPass(
        texturePass,
        [](Ant::Render::RenderGraphRasterEncoder&)
        {
            throw std::runtime_error("texture pass failed");
        });

    CHECK_THROWS_WITH(textureGraph.Execute(textureCommandList), "texture pass failed");
    REQUIRE(textureEvents.size() == 3);
    CHECK(textureEvents[0].m_Name == "Transition");
    CHECK(textureEvents[1].m_Name == "BeginTexture");
    CHECK(textureEvents[2].m_Name == "EndTexture");

    TestSwapChain swapChain;
    std::vector<Event> swapChainEvents;
    RecordingCommandList swapChainCommandList(swapChainEvents);
    Ant::Render::RenderGraphBuilder swapChainGraph("ThrowingSwapChainFrame");
    const Ant::Render::RenderGraphSwapChainHandle backBuffer =
        swapChainGraph.ImportSwapChain(Ant::Render::RenderGraphSwapChainImportDesc{
            .m_Name = "BackBuffer",
            .m_SwapChain = &swapChain,
        });
    Ant::Render::RenderGraphRasterPassDesc swapChainPass;
    swapChainPass.m_Name = "ThrowingSwapChainPass";
    swapChainPass.m_SwapChainTarget = backBuffer;
    swapChainGraph.AddRasterPass(
        swapChainPass,
        [](Ant::Render::RenderGraphRasterEncoder&)
        {
            throw std::runtime_error("swap-chain pass failed");
        });

    CHECK_THROWS_WITH(swapChainGraph.Execute(swapChainCommandList), "swap-chain pass failed");
    REQUIRE(swapChainEvents.size() == 2);
    CHECK(swapChainEvents[0].m_Name == "BeginSwapChain");
    CHECK(swapChainEvents[1].m_Name == "EndSwapChain");
}

TEST_CASE("RenderGraph rejects resource and pass mutation while executing", "[RenderCore][RenderGraph]")
{
    TestSwapChain swapChain;
    TestTexture texture(Ant::RHI::TextureDesc{
        .m_Width = 32,
        .m_Height = 32,
        .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
        .m_Usage = Ant::RHI::TextureUsage::RenderTarget,
        .m_DebugName = "MutationTarget",
    });
    std::vector<Event> events;
    RecordingCommandList commandList(events);

    Ant::Render::RenderGraphBuilder graph("MutationFrame");
    const Ant::Render::RenderGraphSwapChainHandle backBuffer =
        graph.ImportSwapChain(Ant::Render::RenderGraphSwapChainImportDesc{
            .m_Name = "BackBuffer",
            .m_SwapChain = &swapChain,
        });

    Ant::Render::RenderGraphRasterPassDesc pass;
    pass.m_Name = "MutatingPass";
    pass.m_SwapChainTarget = backBuffer;
    graph.AddRasterPass(
        pass,
        [&](Ant::Render::RenderGraphRasterEncoder&)
        {
            (void)graph.ImportTexture(Ant::Render::RenderGraphTextureImportDesc{
                .m_Name = "LateTexture",
                .m_Texture = &texture,
            });
        });

    CHECK_THROWS_AS(graph.Execute(commandList), std::logic_error);

    Ant::Render::RenderGraphBuilder passGraph("PassMutationFrame");
    const Ant::Render::RenderGraphSwapChainHandle passGraphBackBuffer =
        passGraph.ImportSwapChain(Ant::Render::RenderGraphSwapChainImportDesc{
            .m_Name = "BackBuffer",
            .m_SwapChain = &swapChain,
        });
    Ant::Render::RenderGraphRasterPassDesc mutatingPass;
    mutatingPass.m_Name = "PassMutation";
    mutatingPass.m_SwapChainTarget = passGraphBackBuffer;
    passGraph.AddRasterPass(
        mutatingPass,
        [&](Ant::Render::RenderGraphRasterEncoder&)
        {
            Ant::Render::RenderGraphRasterPassDesc latePass;
            latePass.m_Name = "LatePass";
            latePass.m_SwapChainTarget = passGraphBackBuffer;
            passGraph.AddRasterPass(latePass, [](Ant::Render::RenderGraphRasterEncoder&) {});
        });

    CHECK_THROWS_AS(passGraph.Execute(commandList), std::logic_error);
}

TEST_CASE("RenderGraph schedules an out-of-order shadow producer and records a declared draw", "[RenderCore][RenderGraph][Shadow]")
{
    using namespace Ant::RHI;
    using namespace Ant::Render;
    Ant::NullRHI::RegisterNullBackend();
    auto device = CreateDevice(DeviceDesc{.m_Backend = RHIBackendType::Null});
    REQUIRE(device != nullptr);
    auto commands = device->CreateCommandList();
    auto color = device->CreateTexture(TextureDesc{.m_Width = 8, .m_Height = 8, .m_Usage = TextureUsage::RenderTarget});
    auto vertices = device->CreateBuffer(BufferDesc{.m_SizeInBytes = 36, .m_Usage = BufferUsage::Vertex});
    auto indices = device->CreateBuffer(BufferDesc{.m_SizeInBytes = 12, .m_Usage = BufferUsage::Index});

    RenderGraphBuilder graph("ShadowGraph");
    const auto depth = graph.CreateTexture(TextureDesc{
        .m_Width = 8, .m_Height = 8, .m_Format = Format::D32Float,
        .m_Usage = TextureUsage::DepthStencil | TextureUsage::ShaderResource, .m_DebugName = "ShadowDepth"});
    const auto target = graph.ImportTexture({.m_Texture = color.Get(), .m_FinalAccess = ResourceAccess::RenderTarget});
    const auto vertex = graph.ImportBuffer({.m_Buffer = vertices.Get()});
    const auto index = graph.ImportBuffer({.m_Buffer = indices.Get()});
    bool wroteDepth = false;
    bool sampledDepth = false;
    graph.AddRasterPass({
        .m_Name = "Lighting", .m_ColorTarget = target, .m_ReadTextures = {depth}},
        [&](RenderGraphRasterEncoder& encoder)
        {
            REQUIRE(wroteDepth);
            CHECK_THROWS_AS(encoder.SetGraphicsPipeline(GraphicsPipeline::DepthOnly), std::invalid_argument);
            encoder.SetGraphicsPipeline(GraphicsPipeline::Surface);
            CHECK_THROWS_AS(encoder.BindVertexBuffer(*vertices, 12, 3), std::invalid_argument);
            encoder.SetShadowMap(depth);
            sampledDepth = true;
        });
    graph.AddRasterPass({
        .m_Name = "ShadowDepthPass", .m_DepthTarget = depth, .m_ReadBuffers = {vertex, index}},
        [&](RenderGraphRasterEncoder& encoder)
        {
            CHECK_THROWS_AS(encoder.SetGraphicsPipeline(GraphicsPipeline::Surface), std::invalid_argument);
            encoder.SetGraphicsPipeline(GraphicsPipeline::DepthOnly);
            CHECK_THROWS_AS(encoder.DrawIndexed(3), std::logic_error);
            encoder.SetMeshUniformData({});
            encoder.BindVertexBuffer(*vertices, 12, 3);
            encoder.BindIndexBuffer(*indices, IndexFormat::Uint32);
            CHECK_THROWS_AS(encoder.DrawIndexed(6), std::invalid_argument);
            encoder.DrawIndexed(3);
            wroteDepth = true;
        });

    const std::string dump = graph.Dump();
    CHECK(dump.find("lifetime=0..1") != std::string::npos);
    CHECK(dump.find("pass Lighting raster after=ShadowDepthPass") != std::string::npos);
    commands->Begin();
    CHECK_THROWS_AS(commands->SetGraphicsPipeline(GraphicsPipeline::Surface), std::logic_error);
    graph.Execute(*device, *commands);
    CHECK(sampledDepth);
    CHECK(color->GetCurrentAccess() == ResourceAccess::RenderTarget);
    CHECK_THROWS_AS(graph.Execute(*device, *commands), std::logic_error);
    commands->End();
    CHECK(device->GetGraphicsQueue().Execute(*commands) > 0);

    graph.Reset();
    const auto replacement = graph.CreateTexture(TextureDesc{.m_Usage = TextureUsage::RenderTarget});
    CHECK(replacement != depth);
    CHECK_THROWS_AS(graph.AddRasterPass({.m_Name = "Stale", .m_DepthTarget = depth}, [](auto&) {}),
                    std::invalid_argument);
}

TEST_CASE("RenderGraph surface outputs are distinct full-precision targets sharing prepass depth", "[RenderCore][RenderGraph]")
{
    using namespace Ant::Render;
    using namespace Ant::RHI;
    RenderGraphBuilder graph("Surface");
    const auto make = [&](Format format, std::uint32_t width = 16) {
        return graph.CreateTexture({.m_Width = width, .m_Height = 16, .m_Format = format,
            .m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource});
    };
    const auto depth = graph.CreateTexture({.m_Width = 16, .m_Height = 16, .m_Format = Format::D32Float,
        .m_Usage = TextureUsage::DepthStencil | TextureUsage::ShaderResource});
    const auto header = make(Format::R16G16B16A16Float);
    const auto draw = [](auto&) {};
    graph.AddRasterPass({.m_Name = "Depth", .m_DepthTarget = depth}, draw);
    RenderGraphRasterPassDesc pass{.m_Name = "Store", .m_ColorTarget = header, .m_DepthTarget = depth};
    pass.m_DepthAttachment.m_bPrepassedDepth = true;
    pass.m_DepthLoad = AttachmentLoadOp::Load;
    auto& targets = pass.m_SurfaceTargets;
    for (auto& target : targets) target = make(Format::R32G32B32A32Float);
    const auto last = targets.back();
    targets.back() = {};
    CHECK_THROWS_AS(graph.AddRasterPass(pass, draw), std::invalid_argument);
    targets.back() = targets.front();
    CHECK_THROWS_AS(graph.AddRasterPass(pass, draw), std::invalid_argument);
    targets.back() = make(Format::R16G16B16A16Float);
    CHECK_THROWS_AS(graph.AddRasterPass(pass, draw), std::invalid_argument);
    targets.back() = make(Format::R32G32B32A32Float, 32);
    CHECK_THROWS_AS(graph.AddRasterPass(pass, draw), std::invalid_argument);
    targets.back() = last;
    pass.m_DepthLoad = AttachmentLoadOp::Clear;
    CHECK_THROWS_AS(graph.AddRasterPass(pass, draw), std::invalid_argument);
    pass.m_DepthLoad = AttachmentLoadOp::Load;
    graph.AddRasterPass(pass, draw);
    graph.AddRasterPass({.m_Name = "Resolve", .m_ColorTarget = make(Format::R16G16B16A16Float),
        .m_ReadTextures = {header, targets[0], targets[1], targets[2], targets[3]}}, draw);
    CHECK_NOTHROW(graph.Dump());
}

TEST_CASE("RenderGraph rejects cycles, unproduced contents, and resource handles from other graphs", "[RenderCore][RenderGraph]")
{
    using namespace Ant::Render;
    using namespace Ant::RHI;
    RenderGraphBuilder graph("Hazards");
    RenderGraphBuilder other("Other");
    const TextureDesc colorDesc{.m_Usage = TextureUsage::RenderTarget | TextureUsage::ShaderResource};
    const auto first = graph.CreateTexture(colorDesc);
    const auto second = graph.CreateTexture(colorDesc);
    const auto foreign = other.CreateTexture(colorDesc);
    CHECK_THROWS_AS(graph.AddRasterPass({.m_Name = "Foreign", .m_ColorTarget = foreign}, [](auto&) {}),
                    std::invalid_argument);
    graph.AddRasterPass({.m_Name = "First", .m_ColorTarget = first, .m_ReadTextures = {second}}, [](auto&) {});
    CHECK_THROWS_WITH(graph.Dump(), Catch::Matchers::ContainsSubstring("missing producer"));
    graph.AddRasterPass({.m_Name = "Second", .m_ColorTarget = second, .m_ReadTextures = {first}}, [](auto&) {});
    CHECK_THROWS_WITH(graph.Dump(), "RenderGraph dependency cycle");

    graph.Reset();
    const auto discarded = graph.CreateTexture(colorDesc);
    const auto consumer = graph.CreateTexture(colorDesc);
    graph.AddRasterPass({.m_Name = "Discards", .m_ColorTarget = discarded, .m_ColorStore = AttachmentStoreOp::Discard},
                        [](auto&) {});
    graph.AddRasterPass({.m_Name = "ReadsDiscard", .m_ColorTarget = consumer, .m_ReadTextures = {discarded}}, [](auto&) {});
    CHECK_THROWS_WITH(graph.Dump(), Catch::Matchers::ContainsSubstring("no stored producer"));

    static_assert(!std::is_convertible_v<RenderGraphBufferHandle, RenderGraphTextureHandle>);
}

TEST_CASE("RenderGraph executes copy dependencies on NullRHI and restores aborted imports", "[RenderCore][RenderGraph][Copy]")
{
    using namespace Ant::Render;
    using namespace Ant::RHI;
    Ant::NullRHI::RegisterNullBackend();
    auto device = CreateDevice(DeviceDesc{.m_Backend = RHIBackendType::Null});
    REQUIRE(device != nullptr);
    auto commands = device->CreateCommandList();
    auto source = device->CreateBuffer(BufferDesc{.m_SizeInBytes = 16, .m_Usage = BufferUsage::Vertex});
    auto destination = device->CreateBuffer(BufferDesc{.m_SizeInBytes = 16, .m_Usage = BufferUsage::Index});
    RenderGraphBuilder graph("Copy");
    const auto importedSource = graph.ImportBuffer({
        .m_Buffer = source.Get(), .m_FinalAccess = ResourceAccess::VertexOrIndexBuffer});
    const auto importedDestination = graph.ImportBuffer({.m_Buffer = destination.Get()});
    const auto transient = graph.CreateBuffer(BufferDesc{.m_SizeInBytes = 16, .m_Usage = BufferUsage::Copy});
    graph.AddBufferCopyPass({
        .m_Name = "Consume", .m_Source = transient, .m_Destination = importedDestination, .m_SizeInBytes = 8});
    graph.AddBufferCopyPass({
        .m_Name = "Populate", .m_Source = importedSource, .m_Destination = transient, .m_SizeInBytes = 8});
    CHECK_THROWS_AS(graph.AddBufferCopyPass({
        .m_Name = "Overflow", .m_Source = transient, .m_Destination = importedDestination,
        .m_SourceOffset = 9, .m_SizeInBytes = 8}), std::invalid_argument);

    commands->Begin();
    graph.Execute(*device, *commands);
    CHECK(source->GetCurrentAccess() == ResourceAccess::VertexOrIndexBuffer);
    CHECK(destination->GetCurrentAccess() == ResourceAccess::CopyDest);
    commands->Abandon();
    CHECK(destination->GetCurrentAccess() == ResourceAccess::VertexOrIndexBuffer);
}

TEST_CASE("RenderGraph computes with declared storage and emits a versioned graph dump", "[RenderCore][RenderGraph][Compute]")
{
    using namespace Ant::Render;
    using namespace Ant::RHI;
    Ant::NullRHI::RegisterNullBackend();
    auto device = CreateDevice(DeviceDesc{.m_Backend = RHIBackendType::Null});
    auto commands = device->CreateCommandList();
    const BufferDesc storageDesc{.m_SizeInBytes = 4 * sizeof(std::uint32_t), .m_Usage = BufferUsage::Storage};
    auto imported = device->CreateBuffer(storageDesc);
    RenderGraphBuilder graph("Compute");
    const auto output = graph.ImportBuffer({.m_Buffer = imported.Get(), .m_FinalAccess = ResourceAccess::CopySource});
    const auto undeclared = graph.CreateBuffer(storageDesc);
    graph.AddComputePass({.m_Name = "Fill", .m_WriteBuffers = {output}}, [&](RenderGraphComputeEncoder& encoder)
    {
        CHECK_THROWS_AS(encoder.Dispatch(1), std::logic_error);
        encoder.SetComputePipeline(ComputePipeline::FillUint32);
        CHECK_THROWS_AS(encoder.BindStorageBuffer(0, undeclared), std::invalid_argument);
        CHECK_THROWS_AS(encoder.BindStorageBuffer(1, output), std::invalid_argument);
        encoder.BindStorageBuffer(0, output);
        CHECK_THROWS_AS(encoder.Dispatch(1), std::logic_error);

        const std::array<std::uint32_t, 3> truncatedConstants{2, 0, 4};
        CHECK_THROWS_AS(encoder.SetConstants(truncatedConstants), std::invalid_argument);
        CHECK_THROWS_AS(encoder.SetConstants(FillUint32Constants{2, 0, 4, 1}), std::invalid_argument);
        encoder.SetConstants(FillUint32Constants{2, 0, 4, 0});
        CHECK_THROWS_AS(encoder.Dispatch(0), std::invalid_argument);
        CHECK_THROWS_AS(encoder.Dispatch(MaxComputeGroupsPerDimension + 1), std::invalid_argument);
        CHECK_THROWS_AS(encoder.Dispatch(1, 2), std::invalid_argument);
        encoder.Dispatch(1);

        encoder.SetConstants(FillUint32Constants{3, 2, 3, 0});
        CHECK_THROWS_AS(encoder.Dispatch(1), std::invalid_argument);
        encoder.SetConstants(FillUint32Constants{3, 1, 2, 0});
        encoder.Dispatch(1);
    });
    graph.AddComputePass({.m_Name = "Refill", .m_WriteBuffers = {output}}, [&](RenderGraphComputeEncoder& encoder)
    {
        encoder.DispatchFillUint32(output, 4, 1);
    });

    const auto parsed = Ant::Json::Parse(graph.DumpJson());
    REQUIRE(parsed);
    const auto& root = parsed.GetValue().GetObject();
    CHECK(root.at("version").ReadInt().GetValue() == 1);
    const auto& passes = root.at("passes").GetArray();
    REQUIRE(passes.size() == 2);
    CHECK(passes.front().GetObject().at("kind").GetString() == "compute");
    const auto& prerequisite = passes.back().GetObject().at("dependsOn").GetArray();
    REQUIRE(prerequisite.size() == 1);
    CHECK(prerequisite.front().ReadInt().GetValue() == 0);
    const auto& resources = root.at("resources").GetArray();
    REQUIRE(resources.size() == 2);
    CHECK(resources.front().GetObject().at("finalAccess").GetString() == "CopySource");
    CHECK(resources.back().GetObject().at("firstUse").IsNull());

    commands->Begin();
    graph.Execute(*device, *commands);
    CHECK(imported->GetCurrentAccess() == ResourceAccess::CopySource);
    commands->End();
    CHECK(device->GetGraphicsQueue().Execute(*commands) > 0);
    CHECK(graph.DumpJson() == Ant::Json::Write(parsed.GetValue()));

    RenderGraphBuilder invalid("MissingDispatch");
    const auto promised = invalid.CreateBuffer(storageDesc);
    invalid.AddComputePass({.m_Name = "MissingDispatch", .m_WriteBuffers = {promised}}, [](auto&) {});
    commands->Begin();
    CHECK_THROWS_WITH(invalid.Execute(*device, *commands), "RenderGraph compute pass did not write each declared output");
    commands->Abandon();
}
