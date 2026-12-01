#include "D3D12ShaderVisibleDescriptorAllocator.h"

#include <limits>
#include <stdexcept>
#include <utility>

namespace Ant::D3D12
{
    void D3D12ShaderVisibleDescriptorAllocator::Initialize(
        ID3D12Device* device,
        std::uint32_t descriptorCount,
        const char* debugName,
        bool shaderVisible)
    {
        std::lock_guard lock(m_Mutex);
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
        m_bShaderVisible = shaderVisible;
        heapDesc.Flags = shaderVisible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
        ThrowIfFailed(
            device->CreateDescriptorHeap(&heapDesc, IID_PPV_ARGS(&m_Heap)),
            debugName != nullptr ? debugName : "Create shader-visible descriptor heap");

        m_DescriptorUsed.assign(descriptorCount, 0);
        m_DescriptorGenerations.assign(descriptorCount, 0);
        m_PendingDescriptors.clear();
        m_DescriptorSize =
            device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    }

    D3D12ShaderVisibleDescriptor D3D12ShaderVisibleDescriptorAllocator::Allocate()
    {
        std::lock_guard lock(m_Mutex);
        ValidateInitialized();
        for (std::uint32_t index = 0; index < m_DescriptorUsed.size(); ++index)
        {
            if (m_DescriptorUsed[index] != 0 ||
                m_DescriptorGenerations[index] == std::numeric_limits<std::uint64_t>::max())
            {
                continue;
            }

            m_DescriptorUsed[index] = 1;
            D3D12ShaderVisibleDescriptor descriptor;
            descriptor.m_Index = index;
            descriptor.m_Generation = ++m_DescriptorGenerations[index];
            descriptor.m_Cpu = m_Heap->GetCPUDescriptorHandleForHeapStart();
            descriptor.m_Cpu.ptr += static_cast<SIZE_T>(index) * m_DescriptorSize;
            if (m_bShaderVisible)
            {
                descriptor.m_Gpu = m_Heap->GetGPUDescriptorHandleForHeapStart();
                descriptor.m_Gpu.ptr += static_cast<UINT64>(index) * m_DescriptorSize;
            }
            return descriptor;
        }

        throw std::runtime_error("D3D12 shader-visible descriptor allocator exhausted");
    }

    void D3D12ShaderVisibleDescriptorAllocator::Free(D3D12ShaderVisibleDescriptor descriptor)
    {
        std::lock_guard lock(m_Mutex);
        ValidateDescriptor(descriptor, 1);
        m_DescriptorUsed[descriptor.m_Index] = 0;
    }

    void D3D12ShaderVisibleDescriptorAllocator::DeferredFree(
        D3D12ShaderVisibleDescriptor descriptor,
        std::uint64_t fenceValue)
    {
        std::lock_guard lock(m_Mutex);
        ValidateDescriptor(descriptor, 1);
        if (fenceValue == 0)
        {
            m_DescriptorUsed[descriptor.m_Index] = 0;
            return;
        }

        m_PendingDescriptors.push_back(PendingDescriptor{
            .m_Descriptor = descriptor,
            .m_FenceValue = fenceValue,
        });
        m_DescriptorUsed[descriptor.m_Index] = 2;
    }

    void D3D12ShaderVisibleDescriptorAllocator::Retire(std::uint64_t completedFenceValue)
    {
        std::lock_guard lock(m_Mutex);
        auto writeIt = m_PendingDescriptors.begin();
        for (auto readIt = m_PendingDescriptors.begin(); readIt != m_PendingDescriptors.end(); ++readIt)
        {
            if (readIt->m_FenceValue <= completedFenceValue)
            {
                ValidateDescriptor(readIt->m_Descriptor, 2);
                m_DescriptorUsed[readIt->m_Descriptor.m_Index] = 0;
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
        if (!m_bShaderVisible || m_Heap == nullptr || m_DescriptorSize == 0 || m_DescriptorUsed.empty())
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

    void D3D12ShaderVisibleDescriptorAllocator::ValidateDescriptor(
        D3D12ShaderVisibleDescriptor descriptor, std::uint8_t state) const
    {
        ValidateInitialized();
        if (descriptor.m_Index >= m_DescriptorUsed.size() ||
            m_DescriptorUsed[descriptor.m_Index] != state ||
            m_DescriptorGenerations[descriptor.m_Index] != descriptor.m_Generation)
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

        if (m_bShaderVisible &&
            descriptor.m_Gpu.ptr != m_Heap->GetGPUDescriptorHandleForHeapStart().ptr + expectedCpuOffset)
        {
            throw std::runtime_error("D3D12 shader-visible descriptor allocator received an invalid GPU handle");
        }
    }
}
