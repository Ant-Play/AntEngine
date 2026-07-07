#include "D3D12CommandQueue.h"
#include "D3D12RHI.h"

#include <catch_amalgamated.hpp>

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
