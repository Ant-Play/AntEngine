#include "D3D12FrameDescriptors.h"

#include <stdexcept>

namespace Ant::D3D12
{
    D3D12FrameDescriptors::D3D12FrameDescriptors(
        D3D12_DESCRIPTOR_HEAP_TYPE type, std::uint32_t pageCapacity, std::size_t maxPages)
        : m_Type(type), m_PageCapacity(pageCapacity), m_MaxPages(maxPages)
    {
        if ((type != D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV && type != D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER) ||
            pageCapacity == 0 || maxPages == 0 ||
            (type == D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER && pageCapacity > D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE))
        {
            throw std::invalid_argument("D3D12 frame descriptors require a shader-visible heap type and valid page limits");
        }
    }

    D3D12FrameDescriptorRange D3D12FrameDescriptors::Allocate(ID3D12Device* device, std::uint32_t count)
    {
        if (device == nullptr || count == 0 || count > m_PageCapacity)
        {
            throw std::invalid_argument("D3D12 frame descriptor request exceeds one page");
        }
        const bool rollsOver = count > m_PageCapacity - m_NextDescriptor;
        const std::size_t pageIndex = m_CurrentPage + (rollsOver ? 1u : 0u);
        if (pageIndex >= m_MaxPages)
        {
            throw std::overflow_error("D3D12 frame descriptor pages exhausted");
        }
        if (pageIndex == m_Pages.size()) ReservePages(device, pageIndex + 1);
        const std::uint32_t first = rollsOver ? 0 : m_NextDescriptor;
        auto* heap = m_Pages[pageIndex].Get();
        const auto increment = device->GetDescriptorHandleIncrementSize(m_Type);
        D3D12FrameDescriptorRange range{
            heap, heap->GetCPUDescriptorHandleForHeapStart(), heap->GetGPUDescriptorHandleForHeapStart(), increment};
        range.m_Cpu = range.CpuAt(first);
        range.m_Gpu = range.GpuAt(first);
        m_CurrentPage = pageIndex;
        m_NextDescriptor = first + count;
        m_UsedCount += count;
        return range;
    }

    void D3D12FrameDescriptors::ReservePages(ID3D12Device* device, std::size_t count)
    {
        if (!device || count > m_MaxPages)
            throw std::invalid_argument("Invalid D3D12 descriptor reservation");
        while (m_Pages.size() < count)
        {
            D3D12_DESCRIPTOR_HEAP_DESC desc{};
            desc.Type = m_Type;
            desc.NumDescriptors = m_PageCapacity;
            desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            ComPtr<ID3D12DescriptorHeap> page;
            ThrowIfFailed(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(&page)),
                          "Allocate D3D12 frame descriptor page");
            m_Pages.push_back(std::move(page));
        }
    }

    std::size_t D3D12FrameDescriptors::GetPageCount() const noexcept
    {
        return m_Pages.size();
    }

    void D3D12FrameDescriptors::Reset() noexcept
    {
        m_CurrentPage = 0;
        m_NextDescriptor = 0;
        m_UsedCount = 0;
    }
}
