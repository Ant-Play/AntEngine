#include "D3D12CommandQueue.h"
#include "D3D12RHI.h"

#include <catch_amalgamated.hpp>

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
