#include "D3D12CommandQueue.h"
#include "D3D12Buffer.h"
#include "D3D12RHI.h"
#include "D3D12Texture.h"

#include <catch_amalgamated.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <stdexcept>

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

TEST_CASE("D3D12 command queue rejects invalid submissions before signaling a fence", "[RHI][D3D12][Lifetime]")
{
    Ant::RHI::DeviceDesc desc;
    desc.m_bEnableDebugLayer = false;
    desc.m_bEnableGpuValidation = false;

    std::unique_ptr<Ant::RHI::IRHIDevice> device = Ant::D3D12::CreateD3D12Device(desc);
    std::unique_ptr<Ant::RHI::IRHICommandList> commandList = device->CreateCommandList();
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
}

TEST_CASE("D3D12 static draw buffers allocate default heap resources", "[RHI][D3D12][Buffer]")
{
    Ant::RHI::DeviceDesc desc;
    desc.m_bEnableDebugLayer = false;
    desc.m_bEnableGpuValidation = false;

    std::unique_ptr<Ant::RHI::IRHIDevice> device = Ant::D3D12::CreateD3D12Device(desc);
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

    std::unique_ptr<Ant::RHI::IRHIBuffer> vertexBuffer = device->CreateBuffer(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = sizeof(vertices),
            .m_Usage = Ant::RHI::BufferUsage::Vertex,
            .m_DebugName = "DefaultHeap.Vertices",
        },
        &vertexInitialData);
    std::unique_ptr<Ant::RHI::IRHIBuffer> indexBuffer = device->CreateBuffer(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = sizeof(indices),
            .m_Usage = Ant::RHI::BufferUsage::Index,
            .m_DebugName = "DefaultHeap.Indices",
        },
        &indexInitialData);
    std::unique_ptr<Ant::RHI::IRHIBuffer> uniformBuffer = device->CreateBuffer(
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

    std::unique_ptr<Ant::RHI::IRHIDevice> device = Ant::D3D12::CreateD3D12Device(desc);
    std::unique_ptr<Ant::RHI::IRHITexture> renderTarget = device->CreateTexture(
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
    std::unique_ptr<Ant::RHI::IRHITexture> albedoTexture = device->CreateTexture(
        Ant::RHI::TextureDesc{
            .m_Width = 1,
            .m_Height = 1,
            .m_Format = Ant::RHI::Format::R8G8B8A8Unorm,
            .m_Usage = Ant::RHI::TextureUsage::ShaderResource,
            .m_DebugName = "PixelGate.GreenAlbedo",
        },
        &albedoInitialData);
    std::unique_ptr<Ant::RHI::IRHISampler> sampler =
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
    std::unique_ptr<Ant::RHI::IRHIBuffer> vertexBuffer = device->CreateBuffer(
        Ant::RHI::BufferDesc{
            .m_SizeInBytes = sizeof(vertices),
            .m_Usage = Ant::RHI::BufferUsage::Vertex,
            .m_DebugName = "PixelGate.Vertices",
        },
        &vertexInitialData);
    std::unique_ptr<Ant::RHI::IRHIBuffer> indexBuffer = device->CreateBuffer(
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

    std::unique_ptr<Ant::RHI::IRHICommandList> commandList = device->CreateCommandList();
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
    CHECK(green >= 118u);
    CHECK(green <= 138u);
    CHECK(red <= 8u);
    CHECK(alpha >= 250u);
}

TEST_CASE("D3D12 textured material binding rejects samplers outside the static base-pass contract", "[RHI][D3D12][Material]")
{
    Ant::RHI::DeviceDesc desc;
    desc.m_bEnableDebugLayer = false;
    desc.m_bEnableGpuValidation = false;

    std::unique_ptr<Ant::RHI::IRHIDevice> device = Ant::D3D12::CreateD3D12Device(desc);
    std::unique_ptr<Ant::RHI::IRHICommandList> commandList = device->CreateCommandList();
    std::unique_ptr<Ant::RHI::IRHITexture> renderTarget = device->CreateTexture(
        Ant::RHI::TextureDesc{
            .m_Width = 16,
            .m_Height = 16,
            .m_Format = Ant::RHI::Format::B8G8R8A8Unorm,
            .m_Usage = Ant::RHI::TextureUsage::RenderTarget,
            .m_DebugName = "SamplerContract.Target",
        });
    std::unique_ptr<Ant::RHI::IRHITexture> sampledTexture = device->CreateTexture(
        Ant::RHI::TextureDesc{
            .m_Width = 2,
            .m_Height = 2,
            .m_Format = Ant::RHI::Format::R8G8B8A8Unorm,
            .m_Usage = Ant::RHI::TextureUsage::ShaderResource,
            .m_DebugName = "SamplerContract.Albedo",
        });
    std::unique_ptr<Ant::RHI::IRHISampler> defaultSampler =
        device->CreateSampler(Ant::RHI::SamplerDesc{
            .m_DebugName = "SamplerContract.LinearWrap",
        });
    std::unique_ptr<Ant::RHI::IRHISampler> pointSampler =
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
    CHECK_THROWS_AS(
        commandList->SetMaterialBinding(Ant::RHI::MaterialBinding{
            .m_BaseColor = Ant::RHI::SampledTextureBinding{
                .m_View = sampledTexture->GetDefaultShaderResourceView(),
                .m_Sampler = pointSampler.get(),
            },
            .m_Flags = Ant::RHI::MaterialBindingFlags::HasAlbedoTexture,
        }),
        std::runtime_error);

    commandList->EndTextureRenderPass();
    commandList->End();
    device->GetGraphicsQueue().Execute(*commandList);
    device->GetGraphicsQueue().WaitForIdle();
}
