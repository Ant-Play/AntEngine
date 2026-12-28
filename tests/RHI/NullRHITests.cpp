#include "NullRHI.h"
#include "RHIBackend.h"

#include <catch_amalgamated.hpp>

#include <cstdint>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>

namespace
{
    class ForeignTexture final : public Ant::RHI::IRHITexture
    {
    public:
        class ForeignShaderResourceView final : public Ant::RHI::IRHIShaderResourceView
        {
        public:
            explicit ForeignShaderResourceView(const Ant::RHI::IRHITexture& texture)
                : m_Texture(texture)
            {
            }

            const Ant::RHI::IRHITexture& GetTexture() const noexcept override
            {
                return m_Texture;
            }

            std::string_view GetDebugName() const noexcept override
            {
                return "ForeignAlbedo.SRV";
            }

        private:
            const Ant::RHI::IRHITexture& m_Texture;
        };

        explicit ForeignTexture(Ant::RHI::TextureDesc desc)
            : m_Desc(std::move(desc))
        {
            if (Ant::RHI::HasTextureUsage(m_Desc.m_Usage, Ant::RHI::TextureUsage::ShaderResource))
            {
                m_DefaultShaderResourceView = std::make_unique<ForeignShaderResourceView>(*this);
            }
        }

        const Ant::RHI::TextureDesc& GetDesc() const noexcept override
        {
            return m_Desc;
        }

        const Ant::RHI::IRHIShaderResourceView* GetDefaultShaderResourceView() const noexcept override
        {
            return m_DefaultShaderResourceView.get();
        }

    private:
        Ant::RHI::TextureDesc m_Desc;
        std::unique_ptr<ForeignShaderResourceView> m_DefaultShaderResourceView;
    };

    class ForeignSampler final : public Ant::RHI::IRHISampler
    {
    public:
        const Ant::RHI::SamplerDesc& GetDesc() const noexcept override
        {
            return m_Desc;
        }

    private:
        Ant::RHI::SamplerDesc m_Desc;
    };

    Ant::UniquePtr<Ant::RHI::IRHIDevice> CreateNullDeviceForTest()
    {
        Ant::NullRHI::RegisterNullBackend();

        Ant::RHI::DeviceDesc desc;
        desc.m_Backend = Ant::RHI::RHIBackendType::Null;
        return Ant::RHI::CreateDevice(desc);
    }

    Ant::UniquePtr<Ant::RHI::IRHIBuffer> CreateBuffer(
        Ant::RHI::IRHIDevice& device,
        Ant::RHI::BufferUsage usage,
        std::string debugName)
    {
        if (usage == Ant::RHI::BufferUsage::Vertex)
        {
            const float data[] = {
                0.0f, 0.0f, 0.0f,
                1.0f, 0.0f, 0.0f,
                0.0f, 1.0f, 0.0f,
            };
            const Ant::RHI::BufferDesc desc{
                .m_SizeInBytes = sizeof(data),
                .m_Usage = usage,
                .m_DebugName = std::move(debugName),
            };
            const Ant::RHI::BufferInitialData initialData{
                .m_Data = data,
                .m_SizeInBytes = sizeof(data),
            };

            return device.CreateBuffer(desc, &initialData);
        }

        const std::uint32_t data[] = {0u, 1u, 2u};
        const Ant::RHI::BufferDesc desc{
            .m_SizeInBytes = sizeof(data),
            .m_Usage = usage,
            .m_DebugName = std::move(debugName),
        };
        const Ant::RHI::BufferInitialData initialData{
            .m_Data = data,
            .m_SizeInBytes = sizeof(data),
        };

        return device.CreateBuffer(desc, &initialData);
    }
}

TEST_CASE("NullRHI registers as a backend-neutral device factory", "[RHI][NullRHI]")
{
    Ant::NullRHI::RegisterNullBackend();

    Ant::RHI::DeviceDesc desc;
    desc.m_Backend = Ant::RHI::RHIBackendType::Null;
    Ant::UniquePtr<Ant::RHI::IRHIDevice> device = Ant::RHI::CreateDevice(desc);

    REQUIRE(device != nullptr);
    CHECK(device->GetAdapterName() == "NullRHI");

    Ant::RHI::DeviceDesc defaultDesc;
    Ant::UniquePtr<Ant::RHI::IRHIDevice> defaultDevice =
        Ant::RHI::CreateDevice(defaultDesc);

    REQUIRE(defaultDevice != nullptr);
    CHECK(defaultDevice->GetAdapterName() == "NullRHI");
}

TEST_CASE("NullRHI requires explicit storage capacity for split initial prefixes", "[RHI][NullRHI]")
{
    using namespace Ant::RHI;
    auto device = CreateNullDeviceForTest();
    const std::byte a[]{std::byte{3}, std::byte{6}};
    const std::byte b[]{std::byte{7}, std::byte{9}};
    const std::span<const std::byte> parts[]{a, {}, b};
    BufferDesc desc{16, BufferUsage::Storage};
    BufferInitialData data{nullptr, 4, parts};
    CHECK_THROWS_AS(device->CreateBuffer(desc, &data), std::invalid_argument);
    data.m_bStoragePrefix = true;
    auto buffer = device->CreateBuffer(desc, &data);
    REQUIRE(buffer != nullptr);
    CHECK(buffer->GetDesc().m_SizeInBytes == 16);
    std::byte joined[4]{};
    data.CopyTo(joined);
    CHECK(joined[0] == a[0]);
    CHECK(joined[3] == b[1]);
    desc.m_Usage = BufferUsage::Vertex;
    CHECK_THROWS_AS(device->CreateBuffer(desc, &data), std::invalid_argument);
    desc.m_Usage = BufferUsage::Storage;
    data.m_SizeInBytes = 5;
    CHECK_THROWS_AS(device->CreateBuffer(desc, &data), std::invalid_argument);
    data = {nullptr, 0, {}, true};
    CHECK_THROWS_AS(device->CreateBuffer(desc, &data), std::invalid_argument);
    data = {a, 2, {}, true};
    desc.m_SizeInBytes = 1;
    CHECK_THROWS_AS(device->CreateBuffer(desc, &data), std::invalid_argument);
}

TEST_CASE("NullRHI swap chain rejects direct zero-extent resize", "[RHI][NullRHI][Resize]")
{
    Ant::UniquePtr<Ant::RHI::IRHIDevice> device = CreateNullDeviceForTest();
    Ant::UniquePtr<Ant::RHI::IRHISwapChain> swapChain =
        device->CreateSwapChain(Ant::RHI::SwapChainDesc{});

    CHECK_THROWS_AS(swapChain->Resize(0, 720), std::invalid_argument);
    CHECK_THROWS_AS(swapChain->Resize(1280, 0), std::invalid_argument);
    CHECK_NOTHROW(swapChain->Resize(1280, 720));
}

TEST_CASE("NullRHI validates command-list render-pass ordering", "[RHI][NullRHI]")
{
    Ant::UniquePtr<Ant::RHI::IRHIDevice> device = CreateNullDeviceForTest();
    Ant::UniquePtr<Ant::RHI::IRHICommandList> commandList = device->CreateCommandList();
    REQUIRE(commandList != nullptr);

    CHECK_THROWS_AS(commandList->DrawMesh(Ant::RHI::DrawMeshDesc{}), std::logic_error);

    commandList->Begin();
    CHECK_THROWS_AS(commandList->End(), std::logic_error);

    Ant::RHI::SwapChainDesc swapChainDesc;
    swapChainDesc.m_BackBufferCount = 2;
    Ant::UniquePtr<Ant::RHI::IRHISwapChain> swapChain =
        device->CreateSwapChain(swapChainDesc);
    commandList->BeginSwapChainRenderPass(*swapChain, Ant::RHI::SwapChainRenderPassDesc{});
    CHECK_THROWS_AS(
        commandList->BeginSwapChainRenderPass(*swapChain, Ant::RHI::SwapChainRenderPassDesc{}),
        std::logic_error);
    const auto otherSwapChain = device->CreateSwapChain(swapChainDesc);
    CHECK_THROWS_AS(commandList->EndSwapChainRenderPass(*otherSwapChain), std::logic_error);
    commandList->EndSwapChainRenderPass(*swapChain);
    commandList->End();

    auto& queue = device->GetGraphicsQueue();
    CHECK_THROWS_AS(commandList->Begin(), std::logic_error);
    CHECK(queue.Execute(*commandList) == 1);
    CHECK_THROWS_AS(queue.Execute(*commandList), std::logic_error);
    commandList->Begin();
    commandList->BeginSwapChainRenderPass(*swapChain, Ant::RHI::SwapChainRenderPassDesc{});
    commandList->EndSwapChainRenderPass(*swapChain);
    commandList->End();
    CHECK(queue.Execute(*commandList) == 2);
}

TEST_CASE("NullRHI executes a bounded mesh draw frame and advances fences", "[RHI][NullRHI]")
{
    Ant::UniquePtr<Ant::RHI::IRHIDevice> device = CreateNullDeviceForTest();
    Ant::UniquePtr<Ant::RHI::IRHISwapChain> swapChain =
        device->CreateSwapChain(Ant::RHI::SwapChainDesc{});
    Ant::UniquePtr<Ant::RHI::IRHICommandList> commandList = device->CreateCommandList();
    Ant::UniquePtr<Ant::RHI::IRHIBuffer> vertexBuffer =
        CreateBuffer(*device, Ant::RHI::BufferUsage::Vertex, "NullTriangle.Vertices");
    Ant::UniquePtr<Ant::RHI::IRHIBuffer> indexBuffer =
        CreateBuffer(*device, Ant::RHI::BufferUsage::Index, "NullTriangle.Indices");

    commandList->Begin();
    commandList->BeginSwapChainRenderPass(*swapChain, Ant::RHI::SwapChainRenderPassDesc{});
    commandList->SetMeshUniformData(Ant::RHI::MeshUniformData{});
    commandList->DrawMesh(Ant::RHI::DrawMeshDesc{
        .m_VertexBuffer = vertexBuffer.get(),
        .m_IndexBuffer = indexBuffer.get(),
        .m_VertexStrideInBytes = sizeof(float) * 3,
        .m_VertexCount = 3,
        .m_IndexFormat = Ant::RHI::IndexFormat::Uint32,
        .m_IndexCount = 3,
    });
    commandList->EndSwapChainRenderPass(*swapChain);
    commandList->End();

    Ant::RHI::IRHICommandQueue& queue = device->GetGraphicsQueue();
    const std::uint64_t firstFence = queue.Execute(*commandList);

    CHECK(firstFence == 1u);
    CHECK(queue.GetCompletedFenceValue() == 0u);

    queue.WaitForIdle();

    CHECK(queue.GetCompletedFenceValue() == firstFence);
    CHECK(swapChain->GetCurrentBackBufferIndex() == 0u);

    swapChain->Present(false);

    CHECK(swapChain->GetCurrentBackBufferIndex() == 1u);
}

TEST_CASE("NullRHI validates textured material binding before draw", "[RHI][NullRHI][Material]")
{
    Ant::UniquePtr<Ant::RHI::IRHIDevice> device = CreateNullDeviceForTest();
    Ant::UniquePtr<Ant::RHI::IRHISwapChain> swapChain =
        device->CreateSwapChain(Ant::RHI::SwapChainDesc{});
    Ant::UniquePtr<Ant::RHI::IRHICommandList> commandList = device->CreateCommandList();
    Ant::UniquePtr<Ant::RHI::IRHIBuffer> vertexBuffer =
        CreateBuffer(*device, Ant::RHI::BufferUsage::Vertex, "Textured.Vertices");
    Ant::UniquePtr<Ant::RHI::IRHIBuffer> indexBuffer =
        CreateBuffer(*device, Ant::RHI::BufferUsage::Index, "Textured.Indices");

    const std::uint8_t pixels[] = {
        255, 0, 0, 255,
        0, 255, 0, 255,
        0, 0, 255, 255,
        255, 255, 255, 255,
    };
    const Ant::RHI::TextureInitialData initialData{
        .m_Data = pixels,
        .m_SizeInBytes = sizeof(pixels),
        .m_RowPitchInBytes = 8,
    };
    Ant::UniquePtr<Ant::RHI::IRHITexture> texture = device->CreateTexture(
        Ant::RHI::TextureDesc{
            .m_Width = 2,
            .m_Height = 2,
            .m_Format = Ant::RHI::Format::R8G8B8A8Unorm,
            .m_Usage = Ant::RHI::TextureUsage::ShaderResource,
            .m_DebugName = "NullAlbedo",
        },
        &initialData);
    Ant::UniquePtr<Ant::RHI::IRHISampler> sampler = device->CreateSampler(
        Ant::RHI::SamplerDesc{
            .m_DebugName = "NullAlbedoSampler",
        });
    REQUIRE(texture->GetDefaultShaderResourceView() != nullptr);
    CHECK(&texture->GetDefaultShaderResourceView()->GetTexture() == texture.get());

    commandList->Begin();
    CHECK_THROWS_AS(
        commandList->SetMaterialBinding(Ant::RHI::MaterialBinding{
            .m_BaseColor = Ant::RHI::SampledTextureBinding{
                .m_View = texture->GetDefaultShaderResourceView(),
                .m_Sampler = sampler.get(),
            },
            .m_Flags = Ant::RHI::MaterialBindingFlags::HasAlbedoTexture,
        }),
        std::logic_error);

    commandList->BeginSwapChainRenderPass(*swapChain, Ant::RHI::SwapChainRenderPassDesc{});
    commandList->SetMeshUniformData(Ant::RHI::MeshUniformData{});
    commandList->SetMaterialBinding(Ant::RHI::MaterialBinding{
        .m_BaseColor = Ant::RHI::SampledTextureBinding{
            .m_View = texture->GetDefaultShaderResourceView(),
            .m_Sampler = sampler.get(),
        },
        .m_Flags = Ant::RHI::MaterialBindingFlags::HasAlbedoTexture,
    });
    commandList->DrawMesh(Ant::RHI::DrawMeshDesc{
        .m_VertexBuffer = vertexBuffer.get(),
        .m_IndexBuffer = indexBuffer.get(),
        .m_VertexStrideInBytes = sizeof(float) * 3,
        .m_VertexCount = 3,
        .m_IndexFormat = Ant::RHI::IndexFormat::Uint32,
        .m_IndexCount = 3,
    });
    commandList->EndSwapChainRenderPass(*swapChain);
    commandList->End();
}

TEST_CASE("NullRHI rejects invalid material bindings", "[RHI][NullRHI][Material]")
{
    Ant::UniquePtr<Ant::RHI::IRHIDevice> device = CreateNullDeviceForTest();
    Ant::UniquePtr<Ant::RHI::IRHISwapChain> swapChain =
        device->CreateSwapChain(Ant::RHI::SwapChainDesc{});
    Ant::UniquePtr<Ant::RHI::IRHICommandList> commandList = device->CreateCommandList();
    Ant::UniquePtr<Ant::RHI::IRHITexture> renderTargetOnly = device->CreateTexture(
        Ant::RHI::TextureDesc{
            .m_Width = 2,
            .m_Height = 2,
            .m_Format = Ant::RHI::Format::R8G8B8A8Unorm,
            .m_Usage = Ant::RHI::TextureUsage::RenderTarget,
            .m_DebugName = "NotSampled",
        });
    Ant::UniquePtr<Ant::RHI::IRHITexture> sampledTexture = device->CreateTexture(
        Ant::RHI::TextureDesc{
            .m_Width = 2,
            .m_Height = 2,
            .m_Format = Ant::RHI::Format::R8G8B8A8Unorm,
            .m_Usage = Ant::RHI::TextureUsage::ShaderResource,
            .m_DebugName = "SampledAlbedo",
        });
    Ant::UniquePtr<Ant::RHI::IRHISampler> sampler = device->CreateSampler(
        Ant::RHI::SamplerDesc{});
    ForeignTexture foreignTexture(Ant::RHI::TextureDesc{
        .m_Width = 2,
        .m_Height = 2,
        .m_Format = Ant::RHI::Format::R8G8B8A8Unorm,
        .m_Usage = Ant::RHI::TextureUsage::ShaderResource,
        .m_DebugName = "ForeignAlbedo",
    });
    ForeignSampler foreignSampler;

    commandList->Begin();
    commandList->BeginSwapChainRenderPass(*swapChain, Ant::RHI::SwapChainRenderPassDesc{});

    CHECK_THROWS_AS(
        commandList->SetMaterialBinding(Ant::RHI::MaterialBinding{
            .m_BaseColor = Ant::RHI::SampledTextureBinding{
                .m_View = renderTargetOnly->GetDefaultShaderResourceView(),
                .m_Sampler = sampler.get(),
            },
            .m_Flags = Ant::RHI::MaterialBindingFlags::HasAlbedoTexture,
        }),
        std::invalid_argument);

    CHECK_THROWS_AS(
        commandList->SetMaterialBinding(Ant::RHI::MaterialBinding{
            .m_BaseColor = Ant::RHI::SampledTextureBinding{
                .m_View = foreignTexture.GetDefaultShaderResourceView(),
                .m_Sampler = sampler.get(),
            },
            .m_Flags = Ant::RHI::MaterialBindingFlags::HasAlbedoTexture,
        }),
        std::invalid_argument);

    CHECK_THROWS_AS(
        commandList->SetMaterialBinding(Ant::RHI::MaterialBinding{
            .m_BaseColor = Ant::RHI::SampledTextureBinding{
                .m_View = sampledTexture->GetDefaultShaderResourceView(),
                .m_Sampler = &foreignSampler,
            },
            .m_Flags = Ant::RHI::MaterialBindingFlags::HasAlbedoTexture,
        }),
        std::invalid_argument);
}

TEST_CASE("NullRHI rejects invalid resources and unfinished command lists", "[RHI][NullRHI]")
{
    Ant::UniquePtr<Ant::RHI::IRHIDevice> device = CreateNullDeviceForTest();

    CHECK_THROWS_AS(
        device->CreateBuffer(Ant::RHI::BufferDesc{
            .m_SizeInBytes = 0,
            .m_Usage = Ant::RHI::BufferUsage::Vertex,
            .m_DebugName = "InvalidBuffer",
        }),
        std::invalid_argument);

    CHECK_THROWS_AS(
        device->CreateTexture(Ant::RHI::TextureDesc{
            .m_Width = 64,
            .m_Height = 64,
            .m_Format = Ant::RHI::Format::Unknown,
            .m_Usage = Ant::RHI::TextureUsage::RenderTarget,
            .m_DebugName = "InvalidTexture",
        }),
        std::invalid_argument);

    Ant::UniquePtr<Ant::RHI::IRHICommandList> commandList = device->CreateCommandList();
    commandList->Begin();

    CHECK_THROWS_AS(device->GetGraphicsQueue().Execute(*commandList), std::logic_error);
}

TEST_CASE("NullRHI rejects cross-backend texture render-pass targets", "[RHI][NullRHI]")
{
    Ant::UniquePtr<Ant::RHI::IRHIDevice> device = CreateNullDeviceForTest();
    Ant::UniquePtr<Ant::RHI::IRHICommandList> commandList = device->CreateCommandList();
    ForeignTexture foreignTexture(Ant::RHI::TextureDesc{
        .m_Width = 64,
        .m_Height = 64,
        .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
        .m_Usage = Ant::RHI::TextureUsage::RenderTarget,
        .m_DebugName = "ForeignRenderTarget",
    });
    Ant::RHI::TextureRenderPassDesc passDesc;
    passDesc.m_ColorTarget = &foreignTexture;

    commandList->Begin();

    CHECK_THROWS_AS(commandList->BeginTextureRenderPass(passDesc), std::invalid_argument);
}

TEST_CASE("NullRHI rejects draw packets with invalid buffer usages and geometry shape", "[RHI][NullRHI]")
{
    Ant::UniquePtr<Ant::RHI::IRHIDevice> device = CreateNullDeviceForTest();
    Ant::UniquePtr<Ant::RHI::IRHISwapChain> swapChain =
        device->CreateSwapChain(Ant::RHI::SwapChainDesc{});
    Ant::UniquePtr<Ant::RHI::IRHICommandList> commandList = device->CreateCommandList();
    Ant::UniquePtr<Ant::RHI::IRHIBuffer> vertexBuffer =
        CreateBuffer(*device, Ant::RHI::BufferUsage::Vertex, "Valid.Vertices");
    Ant::UniquePtr<Ant::RHI::IRHIBuffer> indexBuffer =
        CreateBuffer(*device, Ant::RHI::BufferUsage::Index, "Valid.Indices");
    Ant::UniquePtr<Ant::RHI::IRHIBuffer> uniformBuffer =
        CreateBuffer(*device, Ant::RHI::BufferUsage::Uniform, "Wrong.Uniform");

    commandList->Begin();
    commandList->BeginSwapChainRenderPass(*swapChain, Ant::RHI::SwapChainRenderPassDesc{});

    CHECK_THROWS_AS(
        commandList->DrawMesh(Ant::RHI::DrawMeshDesc{
            .m_VertexBuffer = uniformBuffer.get(),
            .m_IndexBuffer = indexBuffer.get(),
            .m_VertexStrideInBytes = sizeof(float) * 3,
            .m_VertexCount = 3,
            .m_IndexFormat = Ant::RHI::IndexFormat::Uint32,
            .m_IndexCount = 3,
        }),
        std::invalid_argument);

    CHECK_THROWS_AS(
        commandList->DrawMesh(Ant::RHI::DrawMeshDesc{
            .m_VertexBuffer = vertexBuffer.get(),
            .m_IndexBuffer = uniformBuffer.get(),
            .m_VertexStrideInBytes = sizeof(float) * 3,
            .m_VertexCount = 3,
            .m_IndexFormat = Ant::RHI::IndexFormat::Uint32,
            .m_IndexCount = 3,
        }),
        std::invalid_argument);

    CHECK_THROWS_AS(
        commandList->DrawMesh(Ant::RHI::DrawMeshDesc{
            .m_VertexBuffer = vertexBuffer.get(),
            .m_IndexBuffer = indexBuffer.get(),
            .m_VertexStrideInBytes = sizeof(float) * 2,
            .m_VertexCount = 3,
            .m_IndexFormat = Ant::RHI::IndexFormat::Uint32,
            .m_IndexCount = 3,
        }),
        std::invalid_argument);

    CHECK_THROWS_AS(
        commandList->DrawMesh(Ant::RHI::DrawMeshDesc{
            .m_VertexBuffer = vertexBuffer.get(),
            .m_IndexBuffer = indexBuffer.get(),
            .m_VertexStrideInBytes = sizeof(float) * 3,
            .m_VertexCount = 3,
            .m_IndexFormat = Ant::RHI::IndexFormat::Uint32,
            .m_IndexCount = 2,
        }),
        std::invalid_argument);

    CHECK_THROWS_AS(
        commandList->DrawMesh(Ant::RHI::DrawMeshDesc{
            .m_VertexBuffer = vertexBuffer.get(),
            .m_IndexBuffer = indexBuffer.get(),
            .m_VertexStrideInBytes = sizeof(float) * 3,
            .m_VertexCount = 3,
            .m_IndexFormat = Ant::RHI::IndexFormat::Uint32,
            .m_IndexCount = 3,
            .m_BaseVertex = 1,
        }),
        std::invalid_argument);
}

TEST_CASE("NullRHI validates resource access transitions", "[RHI][NullRHI]")
{
    Ant::UniquePtr<Ant::RHI::IRHIDevice> device = CreateNullDeviceForTest();
    Ant::UniquePtr<Ant::RHI::IRHICommandList> commandList = device->CreateCommandList();
    Ant::UniquePtr<Ant::RHI::IRHITexture> renderTarget = device->CreateTexture(
        Ant::RHI::TextureDesc{
            .m_Width = 64,
            .m_Height = 64,
            .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
            .m_Usage = Ant::RHI::TextureUsage::RenderTarget | Ant::RHI::TextureUsage::ShaderResource,
            .m_DebugName = "GraphColor",
        });
    Ant::UniquePtr<Ant::RHI::IRHITexture> sampledOnly = device->CreateTexture(
        Ant::RHI::TextureDesc{
            .m_Width = 64,
            .m_Height = 64,
            .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
            .m_Usage = Ant::RHI::TextureUsage::ShaderResource,
            .m_DebugName = "SampledOnly",
        });

    commandList->Begin();
    commandList->Transition(Ant::RHI::ResourceTransitionDesc{
        .m_Resource = renderTarget.get(),
        .m_Before = Ant::RHI::ResourceAccess::ShaderResource,
        .m_After = Ant::RHI::ResourceAccess::RenderTarget,
    });
    CHECK(renderTarget->GetCurrentAccess() == Ant::RHI::ResourceAccess::RenderTarget);

    commandList->Transition(Ant::RHI::ResourceTransitionDesc{
        .m_Resource = renderTarget.get(),
        .m_Before = Ant::RHI::ResourceAccess::RenderTarget,
        .m_After = Ant::RHI::ResourceAccess::ShaderResource,
    });
    CHECK(renderTarget->GetCurrentAccess() == Ant::RHI::ResourceAccess::ShaderResource);

    CHECK_THROWS_AS(
        commandList->Transition(Ant::RHI::ResourceTransitionDesc{
            .m_Resource = sampledOnly.get(),
            .m_Before = Ant::RHI::ResourceAccess::ShaderResource,
            .m_After = Ant::RHI::ResourceAccess::RenderTarget,
        }),
        std::invalid_argument);

    CHECK_THROWS_AS(
        commandList->Transition(Ant::RHI::ResourceTransitionDesc{
            .m_Resource = renderTarget.get(),
            .m_Before = Ant::RHI::ResourceAccess::ShaderResource,
            .m_After = Ant::RHI::ResourceAccess::Unknown,
        }),
        std::invalid_argument);
}

TEST_CASE("NullRHI rejects foreign resources even when a transition is a no-op", "[RHI][NullRHI]")
{
    Ant::UniquePtr<Ant::RHI::IRHIDevice> device = CreateNullDeviceForTest();
    Ant::UniquePtr<Ant::RHI::IRHICommandList> commandList = device->CreateCommandList();
    ForeignTexture foreignTexture(Ant::RHI::TextureDesc{
        .m_Width = 64,
        .m_Height = 64,
        .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
        .m_Usage = Ant::RHI::TextureUsage::ShaderResource,
        .m_DebugName = "ForeignSampledTexture",
    });

    commandList->Begin();

    CHECK_THROWS_AS(
        commandList->Transition(Ant::RHI::ResourceTransitionDesc{
            .m_Resource = &foreignTexture,
            .m_Before = Ant::RHI::ResourceAccess::ShaderResource,
            .m_After = Ant::RHI::ResourceAccess::ShaderResource,
        }),
        std::invalid_argument);
}
