#pragma once

#include "D3D12Helpers.h"

#include <cstdint>
#include <vector>

namespace Ant::D3D12
{
    struct D3D12ShaderVisibleDescriptor
    {
        D3D12_CPU_DESCRIPTOR_HANDLE m_Cpu{};
        D3D12_GPU_DESCRIPTOR_HANDLE m_Gpu{};
        std::uint32_t m_Index = 0;
    };

    class D3D12ShaderVisibleDescriptorAllocator final
    {
    public:
        void Initialize(
            ID3D12Device* device,
            std::uint32_t descriptorCount,
            const char* debugName);
        D3D12ShaderVisibleDescriptor Allocate();
        void Free(D3D12ShaderVisibleDescriptor descriptor);
        void DeferredFree(D3D12ShaderVisibleDescriptor descriptor, std::uint64_t fenceValue);
        void Retire(std::uint64_t completedFenceValue);
        [[nodiscard]] ID3D12DescriptorHeap* GetHeap() const noexcept;
        [[nodiscard]] bool Owns(D3D12_GPU_DESCRIPTOR_HANDLE handle) const noexcept;

    private:
        struct PendingDescriptor
        {
            D3D12ShaderVisibleDescriptor m_Descriptor{};
            std::uint64_t m_FenceValue = 0;
        };

        void ValidateInitialized() const;
        void FreeImmediate(D3D12ShaderVisibleDescriptor descriptor);

        ComPtr<ID3D12DescriptorHeap> m_Heap;
        std::vector<std::uint8_t> m_DescriptorUsed;
        std::vector<PendingDescriptor> m_PendingDescriptors;
        std::uint32_t m_DescriptorSize = 0;
    };
}
