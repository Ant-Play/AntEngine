#include "RenderGraphBuilder.h"

#include <catch_amalgamated.hpp>

#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace
{
    struct Event
    {
        std::string m_Name;
        Ant::RHI::ResourceAccess m_Before = Ant::RHI::ResourceAccess::Unknown;
        Ant::RHI::ResourceAccess m_After = Ant::RHI::ResourceAccess::Unknown;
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
        [&](Ant::RHI::IRHICommandList&)
        {
            events.push_back(Event{.m_Name = "DrawScene"});
        });

    Ant::Render::RenderGraphRasterPassDesc uiPass;
    uiPass.m_Name = "SwapChainDebugUI";
    uiPass.m_SwapChainTarget = backBuffer;
    uiPass.m_ReadTextures.push_back(viewport);
    graph.AddRasterPass(
        uiPass,
        [&](Ant::RHI::IRHICommandList&)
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
    CHECK_THROWS_AS(graph.AddRasterPass(missingTarget, [](Ant::RHI::IRHICommandList&) {}), std::invalid_argument);

    Ant::Render::RenderGraphRasterPassDesc duplicateTargets;
    duplicateTargets.m_Name = "DuplicateTargets";
    duplicateTargets.m_SwapChainTarget = backBuffer;
    duplicateTargets.m_ColorTarget = colorTarget;
    CHECK_THROWS_AS(graph.AddRasterPass(duplicateTargets, [](Ant::RHI::IRHICommandList&) {}), std::invalid_argument);

    Ant::Render::RenderGraphRasterPassDesc unsupportedRead;
    unsupportedRead.m_Name = "ReadUnsampled";
    unsupportedRead.m_SwapChainTarget = backBuffer;
    unsupportedRead.m_ReadTextures = {colorTarget};
    CHECK_THROWS_AS(graph.AddRasterPass(unsupportedRead, [](Ant::RHI::IRHICommandList&) {}), std::invalid_argument);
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
        [&](Ant::RHI::IRHICommandList& innerCommandList)
        {
            graph.Execute(innerCommandList);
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
        [](Ant::RHI::IRHICommandList&)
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
        [](Ant::RHI::IRHICommandList&)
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
        [&](Ant::RHI::IRHICommandList&)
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
        [&](Ant::RHI::IRHICommandList&)
        {
            Ant::Render::RenderGraphRasterPassDesc latePass;
            latePass.m_Name = "LatePass";
            latePass.m_SwapChainTarget = passGraphBackBuffer;
            passGraph.AddRasterPass(latePass, [](Ant::RHI::IRHICommandList&) {});
        });

    CHECK_THROWS_AS(passGraph.Execute(commandList), std::logic_error);
}
