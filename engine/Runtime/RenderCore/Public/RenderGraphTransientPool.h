#pragma once

#include "RHIDevice.h"
#include "Templates/SharedPtr.h"

namespace Ant::Render
{
    enum class RenderGraphTransientMode : std::uint8_t { Committed, Placed, Aliased };
    enum class RenderGraphTransientBudgetPolicy : std::uint8_t
    {
        FailFast, WaitForSubmittedWork,
        // Same-queue attachment reuse, otherwise identical to WaitForSubmittedWork.
        OrderedAttachments
    };

    struct RenderGraphTransientUsage
    {
        std::uint64_t m_ReservedBytes = 0;
        std::uint64_t m_PeakReservedBytes = 0;
        std::uint64_t m_BudgetBytes = 0;
        std::uint64_t m_Allocations = 0;
        std::uint64_t m_Reuses = 0;
        std::uint64_t m_Evictions = 0;
        std::uint64_t m_BudgetRejections = 0;
        std::uint64_t m_BudgetWaits = 0;
        std::uint64_t m_OrderedReuses = 0;
        std::uint64_t m_HeapAllocations = 0;
        std::uint64_t m_HeapReuses = 0;
        std::uint64_t m_PlacedResources = 0;
        std::uint64_t m_AliasBarriers = 0;
        std::uint32_t m_HeapTier = 0;
    };

    // One pool belongs to one renderer/device and is acquired on its recording thread.
    class RenderGraphTransientPool final
    {
    public:
        static constexpr std::uint64_t DefaultBudgetBytes = 256ull * 1024 * 1024;
        static constexpr std::size_t DefaultEntryLimit = 128;

        explicit RenderGraphTransientPool(std::uint64_t budgetBytes = DefaultBudgetBytes, std::size_t entryLimit = DefaultEntryLimit,
            RenderGraphTransientMode mode = RenderGraphTransientMode::Committed,
            RenderGraphTransientBudgetPolicy budgetPolicy = RenderGraphTransientBudgetPolicy::FailFast);
        ~RenderGraphTransientPool();
        RenderGraphTransientPool(const RenderGraphTransientPool&) = delete;
        RenderGraphTransientPool& operator=(const RenderGraphTransientPool&) = delete;

        [[nodiscard]] RenderGraphTransientUsage GetUsage() const noexcept { return m_Usage; }
        [[nodiscard]] RenderGraphTransientMode GetMode() const noexcept { return m_Mode; }
        void SetMode(RenderGraphTransientMode mode);
        void Reset() noexcept;

    private:
        friend class RenderGraphBuilder;

        // The submission callback owns the entry for the duration of the recording.
        [[nodiscard]] RHI::IRHIResource* Acquire(RHI::IRHIDevice& device, RHI::IRHICommandList& commands,
            const RHI::TextureDesc& desc);
        [[nodiscard]] RHI::IRHIResource* Acquire(RHI::IRHIDevice& device, RHI::IRHICommandList& commands,
            const RHI::BufferDesc& desc);
        [[nodiscard]] RHI::IRHITransientHeap* AcquireHeap(RHI::IRHIDevice& device,
            RHI::IRHICommandList& commands, std::uint64_t bytes, std::uint64_t alignment, RHI::TransientHeapClass category);
        void CountPlacement(bool overlapsPredecessor) noexcept;
        // Only the graph that acquired a lease may hand it back to another
        // non-overlapping logical resource in the same command list.
        [[nodiscard]] RHI::IRHITexture* ReuseRecordedTexture(std::vector<RHI::IRHITexture*>& retired,
            const RHI::TextureDesc& desc) noexcept;

        struct Entry;
        void CheckDevice(RHI::IRHIDevice& device);
        [[nodiscard]] bool Reserve(std::uint64_t bytes, RHI::IRHICommandQueue& queue,
            std::uint64_t completed, std::uint64_t reuseFence, std::string_view name);
        [[nodiscard]] std::uint64_t FindBudgetFence(std::uint64_t bytes, std::uint64_t completed, std::uint64_t reuseFence) const;
        void AddEntry(const Ant::SharedPtr<Entry>& entry);
        void Lease(const Ant::SharedPtr<Entry>& entry, RHI::IRHICommandList& commands);
        template<class TDesc> RHI::IRHIResource* AcquireInternal(RHI::IRHIDevice& device,
            RHI::IRHICommandList& commands, const TDesc& desc);

        RHI::IRHIDevice* m_Device = nullptr;
        std::vector<Ant::SharedPtr<Entry>> m_Entries;
        RenderGraphTransientUsage m_Usage;
        std::size_t m_EntryLimit;
        RenderGraphTransientMode m_Mode;
        RenderGraphTransientBudgetPolicy m_BudgetPolicy;
    };
}
