#include "RHI.h"

#include <catch_amalgamated.hpp>

#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

namespace
{
    class TestBuffer final : public Ant::RHI::IRHIBuffer
    {
    public:
        explicit TestBuffer(Ant::RHI::BufferDesc desc, std::vector<std::uint8_t> bytes = {})
            : m_Desc(std::move(desc))
            , m_Bytes(std::move(bytes))
        {
        }

        const Ant::RHI::BufferDesc& GetDesc() const noexcept override { return m_Desc; }

        Ant::RHI::BufferDesc m_Desc;
        std::vector<std::uint8_t> m_Bytes;
    };

    class TestTexture final : public Ant::RHI::IRHITexture
    {
    public:
        class TestShaderResourceView final : public Ant::RHI::IRHIShaderResourceView
        {
        public:
            TestShaderResourceView(const Ant::RHI::IRHITexture& texture, std::string debugName)
                : m_Texture(texture)
                , m_DebugName(std::move(debugName))
            {
            }

            const Ant::RHI::IRHITexture& GetTexture() const noexcept override { return m_Texture; }
            std::string_view GetDebugName() const noexcept override { return m_DebugName; }

        private:
            const Ant::RHI::IRHITexture& m_Texture;
            std::string m_DebugName;
        };

        explicit TestTexture(
            Ant::RHI::TextureDesc desc,
            std::vector<std::uint8_t> bytes = {})
            : m_Desc(std::move(desc))
            , m_Bytes(std::move(bytes))
        {
            if (Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::ShaderResource))
            {
                m_DefaultShaderResourceView =
                    std::make_unique<TestShaderResourceView>(*this, m_Desc.m_DebugName + ".SRV");
            }
        }

        const Ant::RHI::TextureDesc& GetDesc() const noexcept override { return m_Desc; }
        const Ant::RHI::IRHIShaderResourceView* GetDefaultShaderResourceView() const noexcept override
        {
            return m_DefaultShaderResourceView.get();
        }

        Ant::RHI::TextureDesc m_Desc;
        std::unique_ptr<TestShaderResourceView> m_DefaultShaderResourceView;
        std::vector<std::uint8_t> m_Bytes;
    };

    class TestSampler final : public Ant::RHI::IRHISampler
    {
    public:
        explicit TestSampler(Ant::RHI::SamplerDesc desc)
            : m_Desc(std::move(desc))
        {
        }

        const Ant::RHI::SamplerDesc& GetDesc() const noexcept override
        {
            return m_Desc;
        }

        Ant::RHI::SamplerDesc m_Desc;
    };

    class TestSwapChain final : public Ant::RHI::IRHISwapChain
    {
    public:
        std::uint32_t GetCurrentBackBufferIndex() const override { return 0; }
        void Resize(std::uint32_t, std::uint32_t) override {}
        void Present(bool) override {}
    };

    class TestCommandList final : public Ant::RHI::IRHICommandList
    {
    public:
        using Ant::RHI::IRHICommandList::BeginSwapChainRenderPass;

        void Begin() override { m_bBegan = true; }
        void Transition(const Ant::RHI::ResourceTransitionDesc& desc) override
        {
            m_LastTransition = desc;
            ++m_TransitionCount;
        }
        void BeginSwapChainRenderPass(
            Ant::RHI::IRHISwapChain&,
            const Ant::RHI::SwapChainRenderPassDesc& desc) override
        {
            m_LastRenderPassDesc = desc;
            m_bRenderPassActive = true;
        }
        void EndSwapChainRenderPass(Ant::RHI::IRHISwapChain&) override
        {
            m_bRenderPassActive = false;
        }
        void BeginTextureRenderPass(const Ant::RHI::TextureRenderPassDesc& desc) override
        {
            m_LastTextureRenderPassDesc = desc;
            m_bRenderPassActive = true;
            m_bTextureRenderPassActive = true;
        }
        void EndTextureRenderPass() override
        {
            m_bRenderPassActive = false;
            m_bTextureRenderPassActive = false;
        }
        void DrawMesh(const Ant::RHI::DrawMeshDesc& desc) override
        {
            m_LastDraw = desc;
            ++m_DrawCount;
        }
        void SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants& constants) override
        {
            m_LastMeshTransformConstants = constants;
            m_bHasMeshTransformConstants = true;
        }
        void SetMeshUniformData(const Ant::RHI::MeshUniformData& uniformData) override
        {
            m_LastMeshUniformData = uniformData;
            m_bHasMeshUniformData = true;
        }
        void SetMaterialBinding(const Ant::RHI::MaterialBinding& binding) override
        {
            m_LastMaterialBinding = binding;
            m_bHasMaterialBinding = true;
        }
        void End() override { m_bEnded = true; }

        bool m_bBegan = false;
        bool m_bRenderPassActive = false;
        bool m_bEnded = false;
        bool m_bTextureRenderPassActive = false;
        bool m_bHasMeshTransformConstants = false;
        bool m_bHasMeshUniformData = false;
        bool m_bHasMaterialBinding = false;
        std::uint32_t m_DrawCount = 0;
        std::uint32_t m_TransitionCount = 0;
        Ant::RHI::DrawMeshDesc m_LastDraw;
        Ant::RHI::ResourceTransitionDesc m_LastTransition;
        Ant::RHI::SwapChainRenderPassDesc m_LastRenderPassDesc;
        Ant::RHI::TextureRenderPassDesc m_LastTextureRenderPassDesc;
        Ant::RHI::MeshTransformConstants m_LastMeshTransformConstants;
        Ant::RHI::MeshUniformData m_LastMeshUniformData;
        Ant::RHI::MaterialBinding m_LastMaterialBinding;
    };

    class TestCommandQueue final : public Ant::RHI::IRHICommandQueue
    {
    public:
        std::uint64_t Execute(Ant::RHI::IRHICommandList&) override
        {
            m_LastSubmittedFenceValue = m_NextFenceValue++;
            return m_LastSubmittedFenceValue;
        }

        std::uint64_t GetCompletedFenceValue() const override
        {
            return m_CompletedFenceValue;
        }

        void WaitForIdle() override
        {
            m_CompletedFenceValue = m_LastSubmittedFenceValue;
        }

        std::uint64_t m_NextFenceValue = 1;
        std::uint64_t m_LastSubmittedFenceValue = 0;
        std::uint64_t m_CompletedFenceValue = 0;
    };

    class TestDevice final : public Ant::RHI::IRHIDevice
    {
    public:
        std::string GetAdapterName() const override { return "TestDevice"; }
        std::unique_ptr<Ant::RHI::IRHISwapChain> CreateSwapChain(const Ant::RHI::SwapChainDesc&) override
        {
            return std::make_unique<TestSwapChain>();
        }
        std::unique_ptr<Ant::RHI::IRHICommandList> CreateCommandList() override
        {
            return std::make_unique<TestCommandList>();
        }
        std::unique_ptr<Ant::RHI::IRHIBuffer> CreateBuffer(
            const Ant::RHI::BufferDesc& desc,
            const Ant::RHI::BufferInitialData* initialData) override
        {
            std::vector<std::uint8_t> bytes;
            if (initialData != nullptr && initialData->m_Data != nullptr && initialData->m_SizeInBytes > 0)
            {
                if (initialData->m_SizeInBytes != desc.m_SizeInBytes)
                {
                    throw std::runtime_error("initial data size mismatch");
                }

                const auto* first = static_cast<const std::uint8_t*>(initialData->m_Data);
                bytes.assign(first, first + initialData->m_SizeInBytes);
            }

            return std::make_unique<TestBuffer>(desc, std::move(bytes));
        }
        std::unique_ptr<Ant::RHI::IRHITexture> CreateTexture(
            const Ant::RHI::TextureDesc& desc,
            const Ant::RHI::TextureInitialData* initialData = nullptr) override
        {
            std::vector<std::uint8_t> bytes;
            if (initialData != nullptr && initialData->m_Data != nullptr && initialData->m_SizeInBytes > 0)
            {
                const auto* first = static_cast<const std::uint8_t*>(initialData->m_Data);
                bytes.assign(first, first + initialData->m_SizeInBytes);
            }

            return std::make_unique<TestTexture>(desc, std::move(bytes));
        }
        std::unique_ptr<Ant::RHI::IRHISampler> CreateSampler(
            const Ant::RHI::SamplerDesc& desc) override
        {
            return std::make_unique<TestSampler>(desc);
        }
        Ant::RHI::IRHICommandQueue& GetGraphicsQueue() override
        {
            throw std::runtime_error("TestDevice does not expose a command queue");
        }
    };
}

TEST_CASE("RHI buffer creation rejects mismatched initial data sizes", "[RHI]")
{
    TestDevice device;
    const std::uint32_t indices[] = {0u, 1u, 2u};
    const Ant::RHI::BufferDesc desc{
        .m_SizeInBytes = sizeof(indices) - 1,
        .m_Usage = Ant::RHI::BufferUsage::Index,
        .m_DebugName = "BadIndices",
    };
    const Ant::RHI::BufferInitialData initialData{
        .m_Data = indices,
        .m_SizeInBytes = sizeof(indices),
    };

    CHECK_THROWS_AS(device.CreateBuffer(desc, &initialData), std::runtime_error);
}

TEST_CASE("RHI format metadata describes back buffer formats", "[RHI]")
{
    CHECK(Ant::RHI::GetFormatInfo(Ant::RHI::Format::B8G8R8A8Unorm).m_BytesPerPixel == 4);
    CHECK(Ant::RHI::GetFormatInfo(Ant::RHI::Format::R8G8B8A8Unorm).m_BytesPerPixel == 4);
    CHECK(Ant::RHI::GetFormatInfo(Ant::RHI::Format::D24UnormS8Uint).m_bIsDepthStencil);
}

TEST_CASE("RHI viewport desc carries dimensions and depth range", "[RHI]")
{
    const Ant::RHI::ViewportDesc viewport(1280.0f, 720.0f);

    CHECK(viewport.m_Width == Catch::Approx(1280.0f));
    CHECK(viewport.m_Height == Catch::Approx(720.0f));
    CHECK(viewport.m_MinDepth == Catch::Approx(0.0f));
    CHECK(viewport.m_MaxDepth == Catch::Approx(1.0f));
}

TEST_CASE("RHI clear color stores normalized rgba values", "[RHI]")
{
    const Ant::RHI::ClearColor color(0.1f, 0.2f, 0.3f, 1.0f);

    CHECK(color.m_R == Catch::Approx(0.1f));
    CHECK(color.m_G == Catch::Approx(0.2f));
    CHECK(color.m_B == Catch::Approx(0.3f));
    CHECK(color.m_A == Catch::Approx(1.0f));
}

TEST_CASE("RHI depth clear value defaults to a far plane clear", "[RHI]")
{
    const Ant::RHI::ClearDepthStencil clear;

    CHECK(clear.m_Depth == Catch::Approx(1.0f));
    CHECK(clear.m_Stencil == 0u);
}

TEST_CASE("RHI swap-chain render pass desc supports optional depth", "[RHI]")
{
    Ant::RHI::SwapChainRenderPassDesc desc;
    desc.m_ColorClear = Ant::RHI::ClearColor(0.2f, 0.3f, 0.4f, 1.0f);

    CHECK(desc.m_ColorClear.m_G == Catch::Approx(0.3f));
    CHECK_FALSE(desc.m_DepthAttachment.m_bEnabled);
    CHECK(desc.m_DepthAttachment.m_Format == Ant::RHI::Format::D24UnormS8Uint);

    desc.m_DepthAttachment.m_bEnabled = true;
    desc.m_DepthAttachment.m_Clear.m_Depth = 0.5f;

    CHECK(desc.m_DepthAttachment.m_bEnabled);
    CHECK(desc.m_DepthAttachment.m_Clear.m_Depth == Catch::Approx(0.5f));
}

TEST_CASE("RHI swap-chain render pass desc can target a viewport sub-rectangle", "[RHI][Viewport]")
{
    Ant::RHI::SwapChainRenderPassDesc desc;
    desc.m_Viewport.m_X = 64.0f;
    desc.m_Viewport.m_Y = 48.0f;
    desc.m_Viewport.m_Width = 800.0f;
    desc.m_Viewport.m_Height = 450.0f;

    CHECK(desc.m_Viewport.m_X == Catch::Approx(64.0f));
    CHECK(desc.m_Viewport.m_Y == Catch::Approx(48.0f));
    CHECK(desc.m_Viewport.m_Width == Catch::Approx(800.0f));
    CHECK(desc.m_Viewport.m_Height == Catch::Approx(450.0f));
}

TEST_CASE("RHI texture usage flags describe render target shader resources", "[RHI][Texture]")
{
    Ant::RHI::TextureUsage usage =
        Ant::RHI::TextureUsage::RenderTarget | Ant::RHI::TextureUsage::ShaderResource;

    CHECK(Ant::RHI::HasTextureUsage(usage, Ant::RHI::TextureUsage::RenderTarget));
    CHECK(Ant::RHI::HasTextureUsage(usage, Ant::RHI::TextureUsage::ShaderResource));
    CHECK_FALSE(Ant::RHI::HasTextureUsage(usage, Ant::RHI::TextureUsage::DepthStencil));

    usage |= Ant::RHI::TextureUsage::DepthStencil;

    CHECK(Ant::RHI::HasTextureUsage(usage, Ant::RHI::TextureUsage::DepthStencil));
}

TEST_CASE("RHI textures describe offscreen render targets with typed shader resource views", "[RHI][Texture]")
{
    TestDevice device;
    const Ant::RHI::TextureDesc desc{
        .m_Width = 1280,
        .m_Height = 720,
        .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
        .m_Usage = Ant::RHI::TextureUsage::RenderTarget | Ant::RHI::TextureUsage::ShaderResource,
        .m_ClearColor = Ant::RHI::ClearColor(0.05f, 0.06f, 0.07f, 1.0f),
        .m_DebugName = "EditorViewport",
    };

    std::unique_ptr<Ant::RHI::IRHITexture> texture = device.CreateTexture(desc);

    REQUIRE(texture != nullptr);
    CHECK(texture->GetDesc().m_Width == 1280u);
    CHECK(texture->GetDesc().m_Height == 720u);
    CHECK(texture->GetDesc().m_Format == Ant::RHI::Format::B8G8R8A8Unorm);
    CHECK(Ant::RHI::HasTextureUsage(texture->GetDesc().m_Usage, Ant::RHI::TextureUsage::RenderTarget));
    CHECK(Ant::RHI::HasTextureUsage(texture->GetDesc().m_Usage, Ant::RHI::TextureUsage::ShaderResource));
    CHECK(texture->GetDesc().m_ClearColor.m_B == Catch::Approx(0.07f));
    CHECK(texture->GetDesc().m_DebugName == "EditorViewport");
    REQUIRE(texture->GetDefaultShaderResourceView() != nullptr);
    CHECK(&texture->GetDefaultShaderResourceView()->GetTexture() == texture.get());
    CHECK(texture->GetDefaultShaderResourceView()->GetDebugName().find("EditorViewport") !=
        std::string_view::npos);
}

TEST_CASE("RHI texture initial data carries CPU pixel rows", "[RHI][Texture]")
{
    TestDevice device;
    const std::uint8_t pixels[] = {
        255, 0, 0, 255,
        0, 255, 0, 255,
        0, 0, 255, 255,
        255, 255, 255, 255,
    };
    const Ant::RHI::TextureDesc desc{
        .m_Width = 2,
        .m_Height = 2,
        .m_Format = Ant::RHI::Format::R8G8B8A8Unorm,
        .m_Usage = Ant::RHI::TextureUsage::ShaderResource,
        .m_DebugName = "InitialTexture",
    };
    const Ant::RHI::TextureInitialData initialData{
        .m_Data = pixels,
        .m_SizeInBytes = sizeof(pixels),
        .m_RowPitchInBytes = 8,
    };

    std::unique_ptr<Ant::RHI::IRHITexture> texture = device.CreateTexture(desc, &initialData);

    REQUIRE(texture != nullptr);
    const auto* testTexture = dynamic_cast<const TestTexture*>(texture.get());
    REQUIRE(testTexture != nullptr);
    CHECK(testTexture->m_Bytes.size() == sizeof(pixels));
    CHECK(testTexture->m_Bytes[4] == 0u);
    CHECK(testTexture->m_Bytes[5] == 255u);
    REQUIRE(testTexture->GetDefaultShaderResourceView() != nullptr);
    CHECK(&testTexture->GetDefaultShaderResourceView()->GetTexture() == testTexture);
    CHECK(testTexture->GetDefaultShaderResourceView()->GetDebugName().find("InitialTexture") !=
        std::string_view::npos);
}

TEST_CASE("RHI samplers describe filter and address modes", "[RHI][Sampler]")
{
    TestDevice device;
    const Ant::RHI::SamplerDesc desc{
        .m_Filter = Ant::RHI::SamplerFilter::Point,
        .m_AddressU = Ant::RHI::SamplerAddressMode::Clamp,
        .m_AddressV = Ant::RHI::SamplerAddressMode::Wrap,
        .m_DebugName = "AlbedoSampler",
    };

    std::unique_ptr<Ant::RHI::IRHISampler> sampler = device.CreateSampler(desc);

    REQUIRE(sampler != nullptr);
    CHECK(sampler->GetDesc().m_Filter == Ant::RHI::SamplerFilter::Point);
    CHECK(sampler->GetDesc().m_AddressU == Ant::RHI::SamplerAddressMode::Clamp);
    CHECK(sampler->GetDesc().m_AddressV == Ant::RHI::SamplerAddressMode::Wrap);
    CHECK(sampler->GetDesc().m_DebugName == "AlbedoSampler");
}

TEST_CASE("RHI resources expose type, debug name, and access metadata", "[RHI][Resource]")
{
    TestBuffer buffer(Ant::RHI::BufferDesc{
        .m_SizeInBytes = 64,
        .m_Usage = Ant::RHI::BufferUsage::Vertex,
        .m_DebugName = "Vertices",
    });
    TestTexture texture(Ant::RHI::TextureDesc{
        .m_Width = 64,
        .m_Height = 64,
        .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
        .m_Usage = Ant::RHI::TextureUsage::RenderTarget | Ant::RHI::TextureUsage::ShaderResource,
        .m_DebugName = "ColorTarget",
    });

    CHECK(buffer.GetResourceType() == Ant::RHI::RHIResourceType::Buffer);
    CHECK(buffer.GetDebugName() == "Vertices");
    CHECK(buffer.GetCurrentAccess() == Ant::RHI::ResourceAccess::VertexOrIndexBuffer);

    CHECK(texture.GetResourceType() == Ant::RHI::RHIResourceType::Texture);
    CHECK(texture.GetDebugName() == "ColorTarget");
    CHECK(texture.GetCurrentAccess() == Ant::RHI::ResourceAccess::Unknown);
}

TEST_CASE("RHI command list records backend-neutral resource transitions", "[RHI][Resource]")
{
    TestTexture texture(Ant::RHI::TextureDesc{
        .m_Width = 64,
        .m_Height = 64,
        .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
        .m_Usage = Ant::RHI::TextureUsage::RenderTarget | Ant::RHI::TextureUsage::ShaderResource,
        .m_DebugName = "ColorTarget",
    });
    TestCommandList commandList;

    commandList.Transition(Ant::RHI::ResourceTransitionDesc{
        .m_Resource = &texture,
        .m_Before = Ant::RHI::ResourceAccess::ShaderResource,
        .m_After = Ant::RHI::ResourceAccess::RenderTarget,
    });

    CHECK(commandList.m_TransitionCount == 1);
    CHECK(commandList.m_LastTransition.m_Resource == &texture);
    CHECK(commandList.m_LastTransition.m_Before == Ant::RHI::ResourceAccess::ShaderResource);
    CHECK(commandList.m_LastTransition.m_After == Ant::RHI::ResourceAccess::RenderTarget);
}

TEST_CASE("RHI command list exposes texture render pass boundaries", "[RHI][Texture]")
{
    TestTexture texture(Ant::RHI::TextureDesc{
        .m_Width = 640,
        .m_Height = 360,
        .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
        .m_Usage = Ant::RHI::TextureUsage::RenderTarget | Ant::RHI::TextureUsage::ShaderResource,
        .m_DebugName = "ViewportTexture",
    });
    TestCommandList commandList;
    Ant::RHI::TextureRenderPassDesc passDesc;
    passDesc.m_ColorTarget = &texture;
    passDesc.m_ColorClear = Ant::RHI::ClearColor(0.1f, 0.2f, 0.3f, 1.0f);
    passDesc.m_DepthAttachment.m_bEnabled = true;
    passDesc.m_Viewport = Ant::RHI::ViewportDesc(640.0f, 360.0f);

    commandList.Begin();
    commandList.BeginTextureRenderPass(passDesc);

    CHECK(commandList.m_bRenderPassActive);
    CHECK(commandList.m_bTextureRenderPassActive);
    CHECK(commandList.m_LastTextureRenderPassDesc.m_ColorTarget == &texture);
    CHECK(commandList.m_LastTextureRenderPassDesc.m_ColorClear.m_G == Catch::Approx(0.2f));
    CHECK(commandList.m_LastTextureRenderPassDesc.m_DepthAttachment.m_bEnabled);
    CHECK(commandList.m_LastTextureRenderPassDesc.m_Viewport.m_Width == Catch::Approx(640.0f));

    commandList.EndTextureRenderPass();
    commandList.End();

    CHECK_FALSE(commandList.m_bRenderPassActive);
    CHECK_FALSE(commandList.m_bTextureRenderPassActive);
    CHECK(commandList.m_bEnded);
}

TEST_CASE("RHI command list exposes swap-chain render pass boundaries", "[RHI]")
{
    TestSwapChain swapChain;
    TestCommandList commandList;

    commandList.Begin();
    commandList.BeginSwapChainRenderPass(swapChain, Ant::RHI::ClearColor(0.0f, 0.0f, 0.0f, 1.0f));
    CHECK(commandList.m_bBegan);
    CHECK(commandList.m_bRenderPassActive);

    commandList.EndSwapChainRenderPass(swapChain);
    commandList.End();

    CHECK_FALSE(commandList.m_bRenderPassActive);
    CHECK(commandList.m_bEnded);
}

TEST_CASE("RHI legacy swap-chain render pass API adapts to render pass desc", "[RHI]")
{
    TestSwapChain swapChain;
    TestCommandList commandList;

    commandList.BeginSwapChainRenderPass(
        swapChain,
        Ant::RHI::ClearColor(0.3f, 0.4f, 0.5f, 1.0f));

    CHECK(commandList.m_bRenderPassActive);
    CHECK(commandList.m_LastRenderPassDesc.m_ColorClear.m_R == Catch::Approx(0.3f));
    CHECK(commandList.m_LastRenderPassDesc.m_ColorClear.m_G == Catch::Approx(0.4f));
    CHECK_FALSE(commandList.m_LastRenderPassDesc.m_DepthAttachment.m_bEnabled);
}

TEST_CASE("RHI buffers describe CPU-to-GPU mesh data", "[RHI]")
{
    TestDevice device;
    const std::uint32_t indices[] = {0u, 1u, 2u};
    const Ant::RHI::BufferDesc desc{
        .m_SizeInBytes = sizeof(indices),
        .m_Usage = Ant::RHI::BufferUsage::Index,
        .m_DebugName = "TriangleIndices",
    };
    const Ant::RHI::BufferInitialData initialData{
        .m_Data = indices,
        .m_SizeInBytes = sizeof(indices),
    };

    std::unique_ptr<Ant::RHI::IRHIBuffer> buffer = device.CreateBuffer(desc, &initialData);

    REQUIRE(buffer != nullptr);
    CHECK(buffer->GetDesc().m_SizeInBytes == sizeof(indices));
    CHECK(buffer->GetDesc().m_Usage == Ant::RHI::BufferUsage::Index);
    CHECK(buffer->GetDesc().m_DebugName == "TriangleIndices");

    const auto* testBuffer = dynamic_cast<const TestBuffer*>(buffer.get());
    REQUIRE(testBuffer != nullptr);
    CHECK(testBuffer->m_Bytes.size() == sizeof(indices));
}

TEST_CASE("RHI command list records generic mesh draw descriptions", "[RHI]")
{
    TestBuffer vertices(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = 36,
            .m_Usage = Ant::RHI::BufferUsage::Vertex,
            .m_DebugName = "TriangleVertices",
        });
    TestBuffer indices(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = 12,
            .m_Usage = Ant::RHI::BufferUsage::Index,
            .m_DebugName = "TriangleIndices",
        });
    TestCommandList commandList;
    const Ant::RHI::DrawMeshDesc desc{
        .m_VertexBuffer = &vertices,
        .m_IndexBuffer = &indices,
        .m_VertexStrideInBytes = 12,
        .m_VertexCount = 3,
        .m_IndexFormat = Ant::RHI::IndexFormat::Uint32,
        .m_IndexCount = 3,
    };

    commandList.DrawMesh(desc);

    CHECK(commandList.m_DrawCount == 1);
    CHECK(commandList.m_LastDraw.m_VertexBuffer == &vertices);
    CHECK(commandList.m_LastDraw.m_IndexBuffer == &indices);
    CHECK(commandList.m_LastDraw.m_VertexStrideInBytes == 12);
    CHECK(commandList.m_LastDraw.m_IndexFormat == Ant::RHI::IndexFormat::Uint32);
    CHECK(commandList.m_LastDraw.m_IndexCount == 3);
}

TEST_CASE("RHI command list records mesh transform constants", "[RHI]")
{
    TestCommandList commandList;
    Ant::RHI::MeshTransformConstants constants;
    constants.m_LocalToWorld[12] = 10.0f;
    constants.m_ViewProjection[0] = 2.0f;

    commandList.SetMeshTransformConstants(constants);

    REQUIRE(commandList.m_bHasMeshTransformConstants);
    CHECK(commandList.m_LastMeshTransformConstants.m_LocalToWorld[12] == Catch::Approx(10.0f));
    CHECK(commandList.m_LastMeshTransformConstants.m_ViewProjection[0] == Catch::Approx(2.0f));
}

TEST_CASE("RHI command list records split mesh uniform data", "[RHI]")
{
    TestCommandList commandList;
    Ant::RHI::MeshUniformData uniformData;
    uniformData.m_View.m_ViewProjection[0] = 2.0f;
    uniformData.m_Primitive.m_LocalToWorld[12] = 10.0f;
    uniformData.m_Primitive.m_PreviousLocalToWorld[12] = 5.0f;
    uniformData.m_Primitive.m_MaterialBaseColor[0] = 0.25f;
    uniformData.m_Primitive.m_MaterialBaseColor[1] = 0.50f;
    uniformData.m_Primitive.m_MaterialBaseColor[2] = 0.75f;
    uniformData.m_Primitive.m_MaterialBaseColor[3] = 1.00f;
    uniformData.m_Primitive.m_PrimitiveIndex = 4u;
    uniformData.m_Primitive.m_PrimitiveGeneration = 2u;

    commandList.SetMeshUniformData(uniformData);

    REQUIRE(commandList.m_bHasMeshUniformData);
    CHECK(commandList.m_LastMeshUniformData.m_View.m_ViewProjection[0] == Catch::Approx(2.0f));
    CHECK(commandList.m_LastMeshUniformData.m_Primitive.m_LocalToWorld[12] == Catch::Approx(10.0f));
    CHECK(commandList.m_LastMeshUniformData.m_Primitive.m_PreviousLocalToWorld[12] == Catch::Approx(5.0f));
    CHECK(commandList.m_LastMeshUniformData.m_Primitive.m_MaterialBaseColor[0] == Catch::Approx(0.25f));
    CHECK(commandList.m_LastMeshUniformData.m_Primitive.m_MaterialBaseColor[1] == Catch::Approx(0.50f));
    CHECK(commandList.m_LastMeshUniformData.m_Primitive.m_MaterialBaseColor[2] == Catch::Approx(0.75f));
    CHECK(commandList.m_LastMeshUniformData.m_Primitive.m_MaterialBaseColor[3] == Catch::Approx(1.00f));
    CHECK(commandList.m_LastMeshUniformData.m_Primitive.m_PrimitiveIndex == 4u);
    CHECK(commandList.m_LastMeshUniformData.m_Primitive.m_PrimitiveGeneration == 2u);
}

TEST_CASE("RHI command list records base-pass material bindings", "[RHI][Material]")
{
    TestDevice device;
    std::unique_ptr<Ant::RHI::IRHITexture> texture = device.CreateTexture(
        Ant::RHI::TextureDesc{
            .m_Width = 2,
            .m_Height = 2,
            .m_Format = Ant::RHI::Format::R8G8B8A8Unorm,
            .m_Usage = Ant::RHI::TextureUsage::ShaderResource,
            .m_DebugName = "Albedo",
        });
    std::unique_ptr<Ant::RHI::IRHISampler> sampler = device.CreateSampler(
        Ant::RHI::SamplerDesc{
            .m_DebugName = "AlbedoSampler",
        });
    TestCommandList commandList;
    const Ant::RHI::MaterialBinding binding{
        .m_BaseColor = Ant::RHI::SampledTextureBinding{
            .m_View = texture->GetDefaultShaderResourceView(),
            .m_Sampler = sampler.get(),
        },
        .m_Flags = Ant::RHI::MaterialBindingFlags::HasAlbedoTexture,
    };

    commandList.SetMaterialBinding(binding);

    REQUIRE(commandList.m_bHasMaterialBinding);
    REQUIRE(commandList.m_LastMaterialBinding.m_BaseColor.m_View != nullptr);
    CHECK(&commandList.m_LastMaterialBinding.m_BaseColor.m_View->GetTexture() == texture.get());
    CHECK(commandList.m_LastMaterialBinding.m_BaseColor.m_Sampler == sampler.get());
    CHECK(Ant::RHI::HasMaterialBindingFlag(
        commandList.m_LastMaterialBinding.m_Flags,
        Ant::RHI::MaterialBindingFlags::HasAlbedoTexture));
}

TEST_CASE("RHI command queue reports submitted and completed fence values", "[RHI]")
{
    TestCommandList commandList;
    TestCommandQueue commandQueue;

    const std::uint64_t firstFence = commandQueue.Execute(commandList);
    const std::uint64_t secondFence = commandQueue.Execute(commandList);

    CHECK(firstFence == 1u);
    CHECK(secondFence == 2u);
    CHECK(commandQueue.GetCompletedFenceValue() == 0u);

    commandQueue.WaitForIdle();

    CHECK(commandQueue.GetCompletedFenceValue() == secondFence);
}
