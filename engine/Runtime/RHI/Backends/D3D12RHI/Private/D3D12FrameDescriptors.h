#pragma once

#include "D3D12Helpers.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Ant::D3D12
{
    struct D3D12FrameDescriptorRange
    {
        ID3D12DescriptorHeap* m_Heap = nullptr;
        D3D12_CPU_DESCRIPTOR_HANDLE m_Cpu{};
        D3D12_GPU_DESCRIPTOR_HANDLE m_Gpu{};
        std::uint32_t m_Increment = 0;

        [[nodiscard]] D3D12_CPU_DESCRIPTOR_HANDLE CpuAt(std::uint32_t index) const noexcept
        {
            return {m_Cpu.ptr + static_cast<SIZE_T>(index) * m_Increment};
        }
        [[nodiscard]] D3D12_GPU_DESCRIPTOR_HANDLE GpuAt(std::uint32_t index) const noexcept
        {
            return {m_Gpu.ptr + static_cast<UINT64>(index) * m_Increment};
        }
    };

    // Each allocator belongs to a frame context and resets after that context's fence.
    class D3D12FrameDescriptors final
    {
    public:
        D3D12FrameDescriptors(
            D3D12_DESCRIPTOR_HEAP_TYPE type, std::uint32_t pageCapacity, std::size_t maxPages);

        [[nodiscard]] D3D12FrameDescriptorRange Allocate(ID3D12Device* device, std::uint32_t count);
        [[nodiscard]] std::size_t GetPageCount() const noexcept;
        [[nodiscard]] std::uint32_t GetUsedCount() const noexcept { return m_UsedCount; }
        [[nodiscard]] std::uint32_t GetCapacity() const noexcept { return static_cast<std::uint32_t>(m_Pages.size()) * m_PageCapacity; }
        [[nodiscard]] bool CanAppend(const ID3D12DescriptorHeap* page, std::uint32_t count) const noexcept
        {
            return page && m_CurrentPage < m_Pages.size() && page == m_Pages[m_CurrentPage].Get() &&
                count <= m_PageCapacity - m_NextDescriptor;
        }
        void ReservePages(ID3D12Device* device, std::size_t count);
        void Reset() noexcept;

    private:
        D3D12_DESCRIPTOR_HEAP_TYPE m_Type;
        std::uint32_t m_PageCapacity;
        std::size_t m_MaxPages;
        std::size_t m_CurrentPage = 0;
        std::uint32_t m_NextDescriptor = 0;
        std::uint32_t m_UsedCount = 0;
        std::vector<ComPtr<ID3D12DescriptorHeap>> m_Pages;
    };
}
