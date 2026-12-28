#include "D3D12FrameResources.h"

#include <stdexcept>

namespace Ant::D3D12
{
    D3D12FrameResourceRingState::D3D12FrameResourceRingState(std::size_t frameCount)
        : m_SubmittedFenceValues(frameCount, 0)
    {
        if (frameCount == 0)
        {
            throw std::runtime_error("D3D12 frame resource ring requires at least one frame");
        }
    }

    std::size_t D3D12FrameResourceRingState::GetFrameCount() const noexcept
    {
        return m_SubmittedFenceValues.size();
    }

    std::size_t D3D12FrameResourceRingState::GetNextFrameIndex() const noexcept
    {
        return m_NextFrameIndex;
    }

    std::uint64_t D3D12FrameResourceRingState::GetLastSubmittedFenceValue() const noexcept
    {
        std::uint64_t lastSubmittedFenceValue = 0;
        for (const std::uint64_t fenceValue : m_SubmittedFenceValues)
        {
            if (fenceValue > lastSubmittedFenceValue)
            {
                lastSubmittedFenceValue = fenceValue;
            }
        }
        return lastSubmittedFenceValue;
    }

    std::uint64_t D3D12FrameResourceRingState::GetFenceToWaitBeforeAcquire(
        std::uint64_t completedFenceValue) const noexcept
    {
        const std::uint64_t submittedFenceValue = m_SubmittedFenceValues[m_NextFrameIndex];
        return submittedFenceValue > completedFenceValue ? submittedFenceValue : 0;
    }

    std::size_t D3D12FrameResourceRingState::Acquire(std::uint64_t completedFenceValue)
    {
        const std::uint64_t fenceToWait = GetFenceToWaitBeforeAcquire(completedFenceValue);
        if (fenceToWait != 0)
        {
            throw std::runtime_error("D3D12 frame resource acquired before its fence completed");
        }

        const std::size_t frameIndex = m_NextFrameIndex;
        m_SubmittedFenceValues[frameIndex] = 0;
        m_NextFrameIndex = (m_NextFrameIndex + 1) % m_SubmittedFenceValues.size();
        return frameIndex;
    }

    void D3D12FrameResourceRingState::MarkSubmitted(
        std::size_t frameIndex,
        std::uint64_t fenceValue)
    {
        if (frameIndex >= m_SubmittedFenceValues.size())
        {
            throw std::out_of_range("D3D12 frame resource submission index is out of range");
        }

        if (fenceValue == 0)
        {
            throw std::runtime_error("D3D12 frame resource submission requires a non-zero fence value");
        }

        m_SubmittedFenceValues[frameIndex] = fenceValue;
    }

    D3D12FrameContext::D3D12FrameContext(ID3D12Device* device)
    {
        if (device == nullptr)
        {
            throw std::runtime_error("D3D12 frame context requires a valid device");
        }

        ThrowIfFailed(
            device->CreateCommandAllocator(
                D3D12_COMMAND_LIST_TYPE_DIRECT,
                IID_PPV_ARGS(&m_CommandAllocator)),
            "Create D3D12 frame command allocator");
    }

    ID3D12CommandAllocator* D3D12FrameContext::GetCommandAllocator() const noexcept
    {
        return m_CommandAllocator.Get();
    }

    D3D12TransientUniformAllocator& D3D12FrameContext::GetTransientUniformAllocator() noexcept
    {
        return m_TransientUniformAllocator;
    }

    void D3D12FrameContext::RetainSubmittedResources(
        std::vector<ComPtr<ID3D12Resource>>& resources,
        std::vector<ComPtr<ID3D12DescriptorHeap>>& attachmentHeaps,
        std::vector<ComPtr<IUnknown>>& pipelineObjects,
        ID3D12QueryHeap* timestampHeap) noexcept
    {
        m_SubmittedResources.swap(resources);
        m_SubmittedAttachmentHeaps.swap(attachmentHeaps);
        m_SubmittedPipelineObjects.swap(pipelineObjects);
        m_SubmittedTimestampHeap = timestampHeap;
    }

    void D3D12FrameContext::ReleaseSubmittedResources() noexcept
    {
        m_SubmittedResources.clear();
        m_SubmittedAttachmentHeaps.clear();
        m_SubmittedPipelineObjects.clear();
        m_SubmittedTimestampHeap.Reset();
    }

    void D3D12FrameContext::ResetForRecording()
    {
        ThrowIfFailed(m_CommandAllocator->Reset(), "Reset D3D12 frame command allocator");
        ReleaseSubmittedResources();
        m_TransientUniformAllocator.Reset();
        m_TransferUploadAllocator.Reset();
        m_ShaderResourceDescriptors.Reset();
        m_SamplerDescriptors.Reset();
    }

    D3D12FrameResourceRing::D3D12FrameResourceRing(
        ID3D12Device* device,
        std::size_t frameCount)
        : m_State(frameCount)
    {
        m_FrameContexts.reserve(frameCount);
        for (std::size_t frameIndex = 0; frameIndex < frameCount; ++frameIndex)
        {
            m_FrameContexts.push_back(std::make_shared<D3D12FrameContext>(device));
        }
    }

    std::uint64_t D3D12FrameResourceRing::GetFenceToWaitBeforeAcquire(
        std::uint64_t completedFenceValue) const noexcept
    {
        return m_State.GetFenceToWaitBeforeAcquire(completedFenceValue);
    }

    std::uint64_t D3D12FrameResourceRing::GetLastSubmittedFenceValue() const noexcept
    {
        return m_State.GetLastSubmittedFenceValue();
    }

    std::shared_ptr<D3D12FrameContext> D3D12FrameResourceRing::Acquire(std::uint64_t completedFenceValue)
    {
        const std::size_t frameIndex = m_State.Acquire(completedFenceValue);
        auto frameContext = m_FrameContexts[frameIndex];
        frameContext->ResetForRecording();
        return frameContext;
    }

    D3D12FrameContext& D3D12FrameResourceRing::GetInitialFrameContext() const
    {
        return *m_FrameContexts.front();
    }

    void D3D12FrameResourceRing::PrimePeers(ID3D12Device* device, D3D12FrameContext& first)
    {
        // Only the first substantial graphics recording can prime untouched ring
        // slots. Never reset a cursor or touch any slot after the first submission.
        if (m_State.GetLastSubmittedFenceValue() || &first != m_FrameContexts.front().get() ||
            first.GetShaderResourceDescriptors().GetUsedCount() < 512) return;
        const auto srvs = first.GetShaderResourceDescriptors().GetPageCount();
        const auto samplers = first.GetSamplerDescriptors().GetPageCount();
        const auto transfers = first.GetTransferUploadAllocator().GetUsage().m_UsedBytes;
        for (auto& slot : m_FrameContexts)
        {
            if (slot.get() == &first) continue;
            slot->GetShaderResourceDescriptors().ReservePages(device, srvs > 2 ? 2 : srvs);
            slot->GetSamplerDescriptors().ReservePages(device, samplers > 1 ? 1 : samplers);
            if (first.GetTransientUniformAllocator().GetUsage().m_UsedBytes)
                slot->GetTransientUniformAllocator().ReservePages(device, 1);
            if (transfers)
                slot->GetTransferUploadAllocator().ReservePages(device, transfers > 2 * 1024 * 1024 ? 2 : 1);
        }
    }

    void D3D12FrameResourceRing::MarkSubmitted(
        const D3D12FrameContext& frameContext,
        std::uint64_t fenceValue)
    {
        for (std::size_t frameIndex = 0; frameIndex < m_FrameContexts.size(); ++frameIndex)
        {
            if (m_FrameContexts[frameIndex].get() == &frameContext)
            {
                m_State.MarkSubmitted(frameIndex, fenceValue);
                return;
            }
        }

        throw std::runtime_error("D3D12 frame resource submission used an unknown frame context");
    }
}
