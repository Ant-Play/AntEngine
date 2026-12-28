#include "D3D12UploadPages.h"

#include "D3D12Fence.h"

#include <algorithm>
#include <bit>
#include <limits>
#include <stdexcept>

namespace Ant::D3D12
{
    namespace
    {
        std::uint64_t AlignOffset(std::uint64_t offset, std::uint64_t alignment) noexcept
        {
            return (offset + alignment - 1) & ~(alignment - 1);
        }
    }

    struct D3D12UploadPages::Page
    {
        ~Page()
        {
            if (m_Mapped != nullptr)
            {
                m_Buffer->Unmap(0, nullptr);
            }
        }

        ComPtr<ID3D12Resource> m_Buffer;
        ComPtr<ID3D12CommandAllocator> m_Allocator;
        std::vector<ComPtr<ID3D12Resource>> m_Destinations;
        std::uint8_t* m_Mapped = nullptr;
        std::uint64_t m_Capacity = 0;
        std::uint64_t m_Offset = 0;
        std::uint64_t m_Fence = 0;
    };

    D3D12UploadPages::D3D12UploadPages(ID3D12Device* device)
        : m_Device(device)
    {
        m_Pages.reserve(MaxPages);
    }

    D3D12UploadPages::~D3D12UploadPages() = default;

    std::unique_ptr<D3D12UploadPages::Page> D3D12UploadPages::CreatePage(std::uint64_t capacity)
    {
        auto page = std::make_unique<Page>();
        page->m_Capacity = capacity;
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_UPLOAD;
        heap.CreationNodeMask = 1;
        heap.VisibleNodeMask = 1;
        D3D12_RESOURCE_DESC buffer{};
        buffer.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        buffer.Width = capacity;
        buffer.Height = 1;
        buffer.DepthOrArraySize = 1;
        buffer.MipLevels = 1;
        buffer.SampleDesc.Count = 1;
        buffer.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ThrowIfFailed(m_Device->CreateCommittedResource(
                          &heap, D3D12_HEAP_FLAG_NONE, &buffer, D3D12_RESOURCE_STATE_GENERIC_READ,
                          nullptr, IID_PPV_ARGS(&page->m_Buffer)),
                      "Create D3D12 upload page");
        void* mapped = nullptr;
        const D3D12_RANGE readRange{0, 0};
        ThrowIfFailed(page->m_Buffer->Map(0, &readRange, &mapped), "Map D3D12 upload page");
        page->m_Mapped = static_cast<std::uint8_t*>(mapped);
        ThrowIfFailed(m_Device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&page->m_Allocator)),
                      "Create D3D12 upload page command allocator");
        return page;
    }

    void D3D12UploadPages::Retire(std::uint64_t completed)
    {
        for (auto& page : m_Pages)
        {
            if (page->m_Fence != 0 && page->m_Fence <= completed)
            {
                ThrowIfFailed(page->m_Allocator->Reset(), "Reset completed D3D12 upload page");
                page->m_Destinations.clear();
                page->m_Offset = 0;
                page->m_Fence = 0;
            }
        }
    }

    D3D12UploadPages::Page* D3D12UploadPages::Acquire(
        D3D12Fence& fence, std::uint64_t size, std::uint64_t alignment, bool allowWait)
    {
        for (;;)
        {
            Retire(fence.GetCompletedValue());
            for (auto& page : m_Pages)
            {
                const auto offset = AlignOffset(page->m_Offset, alignment);
                if (offset <= page->m_Capacity && size <= page->m_Capacity - offset &&
                    page->m_Fence != std::numeric_limits<std::uint64_t>::max())
                {
                    return page.get();
                }
            }
            const auto capacity = std::max(DefaultPageBytes, std::bit_ceil(size));
            if (m_Pages.size() < MaxPages)
            {
                m_Pages.push_back(CreatePage(capacity));
                return m_Pages.back().get();
            }
            auto reuse = std::ranges::min_element(m_Pages, {}, [](const auto& page) { return page->m_Fence; });
            if ((*reuse)->m_Fence == 0)
            {
                *reuse = CreatePage(capacity);
                return reuse->get();
            }
            if ((*reuse)->m_Fence == std::numeric_limits<std::uint64_t>::max())
            {
                throw std::runtime_error("D3D12 upload pages are invalid after queue signal failure");
            }
            if (!allowWait)
                return nullptr;
            fence.WaitForValue((*reuse)->m_Fence);
        }
    }

    std::uint64_t D3D12UploadPages::Submit(
        ID3D12CommandQueue& queue, D3D12Fence& fence, ID3D12Resource& destination,
        std::uint64_t size, std::uint64_t alignment, const Record& record, bool allowWait)
    {
        if (size == 0 || size > MaxPageBytes || alignment > MaxPageBytes || !std::has_single_bit(alignment) || !record)
        {
            throw std::invalid_argument("D3D12 upload exceeds page limits or has invalid alignment");
        }
        auto* available = Acquire(fence, size, alignment, allowWait);
        if (!available)
            return 0;
        auto& page = *available;
        const auto offset = AlignOffset(page.m_Offset, alignment);
        page.m_Destinations.emplace_back(&destination);
        try
        {
            if (m_Commands == nullptr)
            {
                ThrowIfFailed(m_Device->CreateCommandList(
                                  0, D3D12_COMMAND_LIST_TYPE_DIRECT, page.m_Allocator.Get(),
                                  nullptr, IID_PPV_ARGS(&m_Commands)),
                              "Create reusable D3D12 upload command list");
            }
            else
            {
                ThrowIfFailed(m_Commands->Reset(page.m_Allocator.Get(), nullptr), "Reset D3D12 upload command list");
            }
            try
            {
                record(*m_Commands.Get(), *page.m_Buffer.Get(), offset, page.m_Mapped + offset);
            }
            catch (...)
            {
                (void)m_Commands->Close();
                throw;
            }
            ThrowIfFailed(m_Commands->Close(), "Close D3D12 upload command list");
        }
        catch (...)
        {
            page.m_Destinations.pop_back();
            throw;
        }
        page.m_Offset = offset + size;
        page.m_Fence = std::numeric_limits<std::uint64_t>::max();
        ID3D12CommandList* lists[] = {m_Commands.Get()};
        queue.ExecuteCommandLists(1, lists);
        page.m_Fence = fence.Signal(&queue);
        return page.m_Fence;
    }

    std::size_t D3D12UploadPages::GetPageCount() const noexcept
    {
        return m_Pages.size();
    }
}
