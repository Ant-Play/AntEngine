#pragma once

#include "D3D12Helpers.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

namespace Ant::D3D12
{
    class D3D12Fence;

    // Submission shares the graphics queue so the upload token can be consumed in queue order.
    class D3D12UploadPages final
    {
    public:
        static constexpr std::uint64_t DefaultPageBytes = 4ull * 1024 * 1024;
        static constexpr std::uint64_t MaxPageBytes = 128ull * 1024 * 1024;
        static constexpr std::size_t MaxPages = 8;

        using Record = std::function<void(
            ID3D12GraphicsCommandList&, ID3D12Resource&, std::uint64_t, std::uint8_t*)>;

        explicit D3D12UploadPages(ID3D12Device* device);
        ~D3D12UploadPages();

        [[nodiscard]] std::uint64_t Submit(
            ID3D12CommandQueue& queue, D3D12Fence& fence, ID3D12Resource& destination,
            std::uint64_t size, std::uint64_t alignment, const Record& record, bool allowWait = true);
        void Retire(std::uint64_t completed);
        [[nodiscard]] std::size_t GetPageCount() const noexcept;

    private:
        struct Page;
        [[nodiscard]] std::unique_ptr<Page> CreatePage(std::uint64_t capacity);
        [[nodiscard]] Page* Acquire(D3D12Fence& fence, std::uint64_t size, std::uint64_t alignment, bool allowWait);

        ComPtr<ID3D12Device> m_Device;
        ComPtr<ID3D12GraphicsCommandList> m_Commands;
        std::vector<std::unique_ptr<Page>> m_Pages;
    };
}
