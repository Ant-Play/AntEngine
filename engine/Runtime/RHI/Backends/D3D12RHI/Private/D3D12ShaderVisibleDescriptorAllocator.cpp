#include "D3D12ShaderVisibleDescriptorAllocator.h"

#include <stdexcept>
#include <utility>

namespace Ant::D3D12
{
    void D3D12ShaderVisibleDescriptorAllocator::Initialize(
        ID3D12Device* device,
        std::uint32_t descriptorCount,
        const char* debugName)
    {
        if (device == nullptr)
        {
            throw std::runtime_error("D3D12 descriptor allocator requires a device");
        }
        if (descriptorCount == 0)
        {
            throw std::runtime_error("D3D12 descriptor allocator requires at least one descriptor");
        }

        D3D12_DESCRIPTOR_HEAP_DESC heapDesc{};
        heapDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        heapDesc.NumDescriptors = descriptorCount;
        heapDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        ThrowIfFailed(
            device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&m_Heap)),
            debugName != nullptr ? debugName : "Create shader-visible descriptor heap");

        m_DescriptorUsed.assign(descriptorCount, 0);
        m_PendingDescriptors.clear();
        m_DescriptorSize =
            device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }

    D3D12ShaderVisibleDescriptor D3D12ShaderVisibleDescriptorAllocator::Allocate()
    {
        ValidateInitialized();
        for (std::uint32_t index = 0; index < m_DescriptorUsed.size(); ++index)
        {
            if (m_DescriptorUsed[index] != 0)
            {
                continue;
            }

            m_DescriptorUsed[index] = 1;
            D3D12ShaderVisibleDescriptor descriptor;
            descriptor.m_Index = index;
            descriptor.m_Cpu = m_Heap->GetCPUDescriptorHandleForHeapStart();
            descriptor.m_Cpu.ptr += static_cast<SIZE_T>(index) * m_DescriptorSize;
            descriptor.m_Gpu = m_Heap->GetGPUDescriptorHandleForHeapStart();
            descriptor.m_Gpu.ptr += static_cast<UINT64>(index) * m_DescriptorSize;
            return descriptor;
        }

        throw std::runtime_error("D3D12 shader-visible descriptor allocator exhausted");
    }

    void D3D12ShaderVisibleDescriptorAllocator::Free(D3D12ShaderVisibleDescriptor descriptor)
    {
        FreeImmediate(descriptor);
    }

    void D3D12ShaderVisibleDescriptorAllocator::DeferredFree(
        D3D12ShaderVisibleDescriptor descriptor,
        std::uint64_t fenceValue)
    {
        if (fenceValue == 0)
        {
            FreeImmediate(descriptor);
            return;
        }

        m_PendingDescriptors.push_back(PendingDescriptor{
            .m_Descriptor = descriptor,
            .m_FenceValue = fenceValue,
        });
    }

    void D3D12ShaderVisibleDescriptorAllocator::Retire(std::uint64_t completedFenceValue)
    {
        auto writeIt = m_PendingDescriptors.begin();
        for (auto readIt = m_PendingDescriptors.begin(); readIt != m_PendingDescriptors.end(); ++readIt)
        {
            if (readIt->m_FenceValue <= completedFenceValue)
            {
                FreeImmediate(readIt->m_Descriptor);
                continue;
            }

            if (writeIt != readIt)
            {
                *writeIt = std::move(*readIt);
            }
            ++writeIt;
        }

        m_PendingDescriptors.erase(writeIt, m_PendingDescriptors.end());
    }

    ID3D12DescriptorHeap* D3D12ShaderVisibleDescriptorAllocator::GetHeap() const noexcept
    {
        return m_Heap.Get();
    }

    bool D3D12ShaderVisibleDescriptorAllocator::Owns(D3D12_GPU_DESCRIPTOR_HANDLE handle) const noexcept
    {
        if (m_Heap == nullptr || m_DescriptorSize == 0 || m_DescriptorUsed.empty())
        {
            return false;
        }

        const D3D12_GPU_DESCRIPTOR_HANDLE first = m_Heap->GetGPUDescriptorHandleForHeapStart();
        const UINT64 last =
            first.ptr + static_cast<UINT64>(m_DescriptorUsed.size()) * m_DescriptorSize;
        return handle.ptr >= first.ptr && handle.ptr < last &&
            ((handle.ptr - first.ptr) % m_DescriptorSize) == 0;
    }

    void D3D12ShaderVisibleDescriptorAllocator::ValidateInitialized() const
    {
        if (m_Heap == nullptr || m_DescriptorSize == 0 || m_DescriptorUsed.empty())
        {
            throw std::runtime_error("D3D12 shader-visible descriptor allocator is not initialized");
        }
    }

    void D3D12ShaderVisibleDescriptorAllocator::FreeImmediate(
        D3D12ShaderVisibleDescriptor descriptor)
    {
        ValidateInitialized();
        if (descriptor.m_Index >= m_DescriptorUsed.size() ||
            m_DescriptorUsed[descriptor.m_Index] == 0 ||
            !Owns(descriptor.m_Gpu))
        {
            throw std::runtime_error("D3D12 shader-visible descriptor allocator received an invalid descriptor");
        }

        const D3D12_CPU_DESCRIPTOR_HANDLE firstCpu = m_Heap->GetCPUDescriptorHandleForHeapStart();
        const SIZE_T expectedCpuOffset =
            static_cast<SIZE_T>(descriptor.m_Index) * m_DescriptorSize;
        if (descriptor.m_Cpu.ptr != firstCpu.ptr + expectedCpuOffset)
        {
            throw std::runtime_error("D3D12 shader-visible descriptor allocator received an invalid CPU handle");
        }

        m_DescriptorUsed[descriptor.m_Index] = 0;
    }
}
