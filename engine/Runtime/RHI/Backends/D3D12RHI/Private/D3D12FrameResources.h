#pragma once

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
        void ResetForRecording();

    private:
        ComPtr<ID3D12CommandAllocator> m_CommandAllocator;
        D3D12TransientUniformAllocator m_TransientUniformAllocator;
    };

    class D3D12FrameResourceRing final
    {
    public:
        D3D12FrameResourceRing(ID3D12Device* device, std::size_t frameCount);

        std::uint64_t GetFenceToWaitBeforeAcquire(std::uint64_t completedFenceValue) const noexcept;
        std::uint64_t GetLastSubmittedFenceValue() const noexcept;
        D3D12FrameContext& Acquire(std::uint64_t completedFenceValue);
        D3D12FrameContext& GetInitialFrameContext() const;
        void MarkSubmitted(const D3D12FrameContext& frameContext, std::uint64_t fenceValue);

    private:
        D3D12FrameResourceRingState m_State;
        std::vector<std::unique_ptr<D3D12FrameContext>> m_FrameContexts;
    };
}
