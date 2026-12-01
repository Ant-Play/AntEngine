#pragma once

#include "D3D12FrameDescriptors.h"
#include "D3D12Helpers.h"
#include "D3D12MeshUniformUpload.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace Ant::D3D12
{
    class D3D12FrameResourceRingState final
    {
    public:
        explicit D3D12FrameResourceRingState(std::size_t frameCount);

        std::size_t GetFrameCount() const noexcept;
        std::size_t GetNextFrameIndex() const noexcept;
        std::uint64_t GetLastSubmittedFenceValue() const noexcept;
        std::uint64_t GetFenceToWaitBeforeAcquire(std::uint64_t completedFenceValue) const noexcept;
        std::size_t Acquire(std::uint64_t completedFenceValue);
        void MarkSubmitted(std::size_t frameIndex, std::uint64_t fenceValue);

    private:
        std::vector<std::uint64_t> m_SubmittedFenceValues;
        std::size_t m_NextFrameIndex = 0;
    };

    class D3D12FrameContext final
    {
    public:
        explicit D3D12FrameContext(ID3D12Device* device);

        ID3D12CommandAllocator* GetCommandAllocator() const noexcept;
        D3D12TransientUniformAllocator& GetTransientUniformAllocator() noexcept;
        D3D12FrameDescriptors& GetShaderResourceDescriptors() noexcept { return m_ShaderResourceDescriptors; }
        D3D12FrameDescriptors& GetSamplerDescriptors() noexcept { return m_SamplerDescriptors; }
        void RetainSubmittedResources(
            std::vector<ComPtr<ID3D12Resource>>& resources,
            std::vector<ComPtr<ID3D12DescriptorHeap>>& attachmentHeaps,
            ID3D12QueryHeap* timestampHeap) noexcept;
        void ReleaseSubmittedResources() noexcept;
        void ResetForRecording();

    private:
        ComPtr<ID3D12CommandAllocator> m_CommandAllocator;
        std::vector<ComPtr<ID3D12Resource>> m_SubmittedResources;
        std::vector<ComPtr<ID3D12DescriptorHeap>> m_SubmittedAttachmentHeaps;
        ComPtr<ID3D12QueryHeap> m_SubmittedTimestampHeap;
        D3D12TransientUniformAllocator m_TransientUniformAllocator;
        D3D12FrameDescriptors m_ShaderResourceDescriptors{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, 256, 128};
        D3D12FrameDescriptors m_SamplerDescriptors{D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, 64, 128};
    };

    class D3D12FrameResourceRing final
    {
    public:
        D3D12FrameResourceRing(ID3D12Device* device, std::size_t frameCount);

        std::uint64_t GetFenceToWaitBeforeAcquire(std::uint64_t completedFenceValue) const noexcept;
        std::uint64_t GetLastSubmittedFenceValue() const noexcept;
        std::shared_ptr<D3D12FrameContext> Acquire(std::uint64_t completedFenceValue);
        D3D12FrameContext& GetInitialFrameContext() const;
        void MarkSubmitted(const D3D12FrameContext& frameContext, std::uint64_t fenceValue);

    private:
        D3D12FrameResourceRingState m_State;
        std::vector<std::shared_ptr<D3D12FrameContext>> m_FrameContexts;
    };
}
