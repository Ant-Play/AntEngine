#include "RenderResource.h"

#include "RHIDevice.h"

#include <catch_amalgamated.hpp>

#include <memory>
#include <stdexcept>
#include <string>

namespace
{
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
        void Begin() override {}
        void Transition(const Ant::RHI::ResourceTransitionDesc&) override {}
        void BeginSwapChainRenderPass(
            Ant::RHI::IRHISwapChain&,
            const Ant::RHI::SwapChainRenderPassDesc&) override {}
        void EndSwapChainRenderPass(Ant::RHI::IRHISwapChain&) override {}
        void BeginTextureRenderPass(const Ant::RHI::TextureRenderPassDesc&) override {}
        void EndTextureRenderPass() override {}
        void SetMeshTransformConstants(const Ant::RHI::MeshTransformConstants&) override {}
        void SetMeshUniformData(const Ant::RHI::MeshUniformData&) override {}
        void SetMaterialBinding(const Ant::RHI::MaterialBinding&) override {}
        void DrawMesh(const Ant::RHI::DrawMeshDesc&) override {}
        void End() override {}
    };

    class TestBuffer final : public Ant::RHI::IRHIBuffer
    {
    public:
        explicit TestBuffer(Ant::RHI::BufferDesc desc)
            : m_Desc(std::move(desc))
        {
        }

        const Ant::RHI::BufferDesc& GetDesc() const noexcept override { return m_Desc; }

    private:
        Ant::RHI::BufferDesc m_Desc;
    };

    class TestTexture final : public Ant::RHI::IRHITexture
    {
    public:
        explicit TestTexture(Ant::RHI::TextureDesc desc)
            : m_Desc(std::move(desc))
        {
        }

        const Ant::RHI::TextureDesc& GetDesc() const noexcept override { return m_Desc; }
        const Ant::RHI::IRHIShaderResourceView* GetDefaultShaderResourceView() const noexcept override
        {
            return nullptr;
        }

    private:
        Ant::RHI::TextureDesc m_Desc;
    };

    class TestCommandQueue final : public Ant::RHI::IRHICommandQueue
    {
    public:
        std::uint64_t Execute(Ant::RHI::IRHICommandList&) override { return ++m_Fence; }
        std::uint64_t GetCompletedFenceValue() const override { return m_Fence; }
        void WaitForIdle() override {}

    private:
        std::uint64_t m_Fence = 0;
    };

    class TestDevice final : public Ant::RHI::IRHIDevice
    {
    public:
        std::string GetAdapterName() const override { return "RenderResourceTest"; }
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
            const Ant::RHI::BufferInitialData*) override
        {
            return std::make_unique<TestBuffer>(desc);
        }
        std::unique_ptr<Ant::RHI::IRHITexture> CreateTexture(
            const Ant::RHI::TextureDesc& desc,
            const Ant::RHI::TextureInitialData* = nullptr) override
        {
            return std::make_unique<TestTexture>(desc);
        }
        std::unique_ptr<Ant::RHI::IRHISampler> CreateSampler(
            const Ant::RHI::SamplerDesc&) override
        {
            return nullptr;
        }
        Ant::RHI::IRHICommandQueue& GetGraphicsQueue() override { return m_Queue; }

    private:
        TestCommandQueue m_Queue;
    };

    class CountingRenderResource final : public Ant::Render::RenderResource
    {
    public:
        int m_InitCount = 0;
        int m_ReleaseCount = 0;
        bool m_bFailNextInit = false;

    private:
        bool InitRHI(Ant::RHI::IRHIDevice&) override
        {
            ++m_InitCount;
            if (m_bFailNextInit)
            {
                m_bFailNextInit = false;
                return false;
            }

            return true;
        }

        void ReleaseRHI() noexcept override
        {
            ++m_ReleaseCount;
        }
    };
}

TEST_CASE("RenderResource has explicit deterministic lifetime states", "[RenderCore][RenderResource]")
{
    TestDevice device;
    CountingRenderResource resource;
    resource.SetDebugName("TriangleResource");

    CHECK(resource.GetState() == Ant::Render::RenderResourceState::Uninitialized);
    CHECK_FALSE(resource.IsInitialized());
    CHECK(resource.GetDebugName() == "TriangleResource");

    REQUIRE(resource.InitResource(device));
    CHECK(resource.GetState() == Ant::Render::RenderResourceState::Initialized);
    CHECK(resource.IsInitialized());
    CHECK(resource.m_InitCount == 1);

    REQUIRE(resource.InitResource(device));
    CHECK(resource.m_InitCount == 1);

    resource.ReleaseResource();
    CHECK(resource.GetState() == Ant::Render::RenderResourceState::Released);
    CHECK_FALSE(resource.IsInitialized());
    CHECK(resource.m_ReleaseCount == 1);

    resource.ReleaseResource();
    CHECK(resource.m_ReleaseCount == 1);
}

TEST_CASE("RenderResource failed init leaves the resource uninitialized", "[RenderCore][RenderResource]")
{
    TestDevice device;
    CountingRenderResource resource;
    resource.m_bFailNextInit = true;

    CHECK_FALSE(resource.InitResource(device));
    CHECK(resource.GetState() == Ant::Render::RenderResourceState::Uninitialized);
    CHECK_FALSE(resource.IsInitialized());
    CHECK(resource.m_InitCount == 1);
    CHECK(resource.m_ReleaseCount == 0);
}
