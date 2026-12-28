#include "RenderGraphTransientPool.h"

#include <algorithm>
#include <atomic>
#include <limits>
#include <type_traits>

namespace Ant::Render
{
    namespace
    {
        constexpr auto InRecording = std::numeric_limits<std::uint64_t>::max();

        bool Compatible(const RHI::TextureDesc& a, const RHI::TextureDesc& b) noexcept
        {
            return a.m_Width == b.m_Width && a.m_Height == b.m_Height && a.m_Format == b.m_Format && a.m_Usage == b.m_Usage &&
                a.m_MipLevels == b.m_MipLevels && a.m_ClearColor.m_R == b.m_ClearColor.m_R &&
                a.m_ClearColor.m_G == b.m_ClearColor.m_G && a.m_ClearColor.m_B == b.m_ClearColor.m_B &&
                a.m_ClearColor.m_A == b.m_ClearColor.m_A;
        }

        bool Compatible(const RHI::BufferDesc& a, const RHI::BufferDesc& b) noexcept
        {
            return a.m_SizeInBytes == b.m_SizeInBytes && a.m_Usage == b.m_Usage;
        }
    }

    struct RenderGraphTransientPool::Entry
    {
        Ant::UniquePtr<RHI::IRHIResource> m_Resource;
        Ant::UniquePtr<RHI::IRHITransientHeap> m_Heap;
        std::uint64_t m_Bytes = 0;
        std::atomic<std::uint64_t> m_AvailableAt{0};

        std::uint64_t GetFenceValue() const noexcept { return m_AvailableAt.load(std::memory_order_acquire); }

        bool IsIdle(std::uint64_t completed) const noexcept
        {
            const auto fence = GetFenceValue();
            return fence != InRecording && fence <= completed;
        }
    };

    RenderGraphTransientPool::RenderGraphTransientPool(std::uint64_t budgetBytes, std::size_t entryLimit,
        RenderGraphTransientMode mode, RenderGraphTransientBudgetPolicy budgetPolicy)
        : m_Usage{.m_BudgetBytes = budgetBytes}, m_EntryLimit(entryLimit), m_Mode(mode), m_BudgetPolicy(budgetPolicy)
    {
        if (!budgetBytes || !entryLimit)
            throw std::invalid_argument("RenderGraph transient pool requires a nonzero budget and entry limit");
    }

    RenderGraphTransientPool::~RenderGraphTransientPool() = default;

    void RenderGraphTransientPool::SetMode(RenderGraphTransientMode mode)
    {
        if (!m_Entries.empty() && mode != m_Mode)
            throw std::logic_error("RenderGraph transient mode cannot change while the pool owns allocations");
        m_Mode = mode;
    }

    void RenderGraphTransientPool::Reset() noexcept
    {
        m_Entries.clear();
        m_Usage = {.m_BudgetBytes = m_Usage.m_BudgetBytes};
        m_Device = nullptr;
    }

    void RenderGraphTransientPool::CheckDevice(RHI::IRHIDevice& device)
    {
        if (m_Device && m_Device != &device)
            throw std::invalid_argument("RenderGraph transient pool cannot be used across devices");
        if (!m_Device)
        {
            m_Device = &device;
            m_Usage.m_HeapTier = device.GetTransientHeapTier();
        }
    }

    std::uint64_t RenderGraphTransientPool::FindBudgetFence(std::uint64_t bytes,
        std::uint64_t completed, std::uint64_t reuseFence) const
    {
        if (m_BudgetPolicy == RenderGraphTransientBudgetPolicy::FailFast)
            return InRecording;

        // Idle entries have already been evicted. Only earlier submitted leases
        // can free space sooner than reusing a compatible pending lease.
        struct SubmittedLease { std::uint64_t m_Fence; std::uint64_t m_Bytes; };
        std::vector<SubmittedLease> pending;
        for (const auto& entry : m_Entries)
        {
            const auto fence = entry->GetFenceValue();
            if (fence > completed && fence < reuseFence)
                pending.push_back({fence, entry->m_Bytes});
        }
        std::ranges::sort(pending, {}, &SubmittedLease::m_Fence);
        auto bytesToEvict = bytes - std::min(bytes, m_Usage.m_BudgetBytes - m_Usage.m_ReservedBytes);
        auto entriesToEvict = m_Entries.size() >= m_EntryLimit ? m_Entries.size() - m_EntryLimit + 1 : 0;
        for (const auto& lease : pending)
        {
            bytesToEvict -= std::min(bytesToEvict, lease.m_Bytes);
            if (entriesToEvict > 0)
                --entriesToEvict;
            if (bytesToEvict == 0 && entriesToEvict == 0)
                return lease.m_Fence;
        }
        return reuseFence;
    }

    bool RenderGraphTransientPool::Reserve(std::uint64_t bytes, RHI::IRHICommandQueue& queue,
        std::uint64_t completed, std::uint64_t reuseFence, std::string_view name)
    {
        if (bytes == InRecording || bytes > m_Usage.m_BudgetBytes)
        {
            ++m_Usage.m_BudgetRejections;
            throw std::runtime_error("RenderGraph transient allocation exceeds the pool budget: " + std::string(name));
        }
        while (bytes > m_Usage.m_BudgetBytes - m_Usage.m_ReservedBytes || m_Entries.size() >= m_EntryLimit)
        {
            const auto victim = std::ranges::find_if(m_Entries, [completed](const auto& entry)
            {
                return entry->IsIdle(completed);
            });
            if (victim == m_Entries.end())
            {
                // A lease held by an open list cannot be retired by a GPU wait.
                // Retry the cache lookup after the submitted leases become reusable.
                const auto fence = FindBudgetFence(bytes, completed, reuseFence);
                if (fence != InRecording && queue.WaitForSubmittedFence(fence))
                {
                    ++m_Usage.m_BudgetWaits;
                    return false;
                }
                ++m_Usage.m_BudgetRejections;
                throw std::runtime_error("RenderGraph transient pool budget is occupied by in-flight resources: " + std::string(name));
            }
            m_Usage.m_ReservedBytes -= (*victim)->m_Bytes;
            m_Entries.erase(victim);
            ++m_Usage.m_Evictions;
        }
        return true;
    }

    void RenderGraphTransientPool::AddEntry(const Ant::SharedPtr<Entry>& entry)
    {
        m_Entries.push_back(entry);
        ++m_Usage.m_Allocations;
        m_Usage.m_ReservedBytes += entry->m_Bytes;
        m_Usage.m_PeakReservedBytes = std::max(m_Usage.m_ReservedBytes, m_Usage.m_PeakReservedBytes);
    }

    void RenderGraphTransientPool::Lease(const Ant::SharedPtr<Entry>& entry, RHI::IRHICommandList& commands)
    {
        const auto previous = entry->m_AvailableAt.exchange(InRecording, std::memory_order_acq_rel);
        try
        {
            commands.OnSubmitFence([entry, previous](std::uint64_t fence)
            {
                // Abandonment did not retire any earlier GPU use. Restore its
                // fence so that eviction still waits for that submission.
                entry->m_AvailableAt.store(fence != 0 ? fence : previous, std::memory_order_release);
            });
        }
        catch (...)
        {
            entry->m_AvailableAt.store(previous, std::memory_order_release);
            throw;
        }
    }

    template<class TDesc>
    RHI::IRHIResource* RenderGraphTransientPool::AcquireInternal(RHI::IRHIDevice& device,
        RHI::IRHICommandList& commands, const TDesc& desc)
    {
        if (!commands.SupportsSubmissionFenceNotifications()) return {};
        CheckDevice(device);
        const auto bytes = device.GetAllocationBytes(desc);
        if (!bytes) return {};
        auto& queue = device.GetGraphicsQueue();
        using Resource = std::conditional_t<std::is_same_v<TDesc, RHI::BufferDesc>, RHI::IRHIBuffer, RHI::IRHITexture>;
        bool ordered = false;
        if constexpr (std::is_same_v<TDesc, RHI::TextureDesc>)
        {
            // A subsequent draw on the same direct queue is already ordered
            // after the previous submission. Reuse the same native allocation,
            // never an alias or a CPU-visible upload, and still transition from
            // its last recorded state. The original fence protects destruction.
            using RHI::TextureUsage;
            ordered = m_BudgetPolicy == RenderGraphTransientBudgetPolicy::OrderedAttachments &&
                m_Mode == RenderGraphTransientMode::Committed && desc.m_MipLevels == 1 &&
                (HasTextureUsage(desc.m_Usage, TextureUsage::RenderTarget) ||
                 HasTextureUsage(desc.m_Usage, TextureUsage::DepthStencil)) &&
                !HasTextureUsage(desc.m_Usage, TextureUsage::UnorderedAccess) &&
                commands.SupportsOrderedAttachmentReuse(queue);
        }
        while (true)
        {
            const auto completed = queue.GetCompletedFenceValue();
            auto reuseFence = InRecording;
            for (const auto& entry : m_Entries)
            {
                const auto fence = entry->GetFenceValue();
                if (fence == InRecording || (fence > completed && m_BudgetPolicy == RenderGraphTransientBudgetPolicy::FailFast))
                    continue;
                const auto* resource = dynamic_cast<const Resource*>(entry->m_Resource.get());
                if (!resource || !Compatible(resource->GetDesc(), desc)) continue;
                if (fence > completed && !ordered)
                {
                    reuseFence = std::min(reuseFence, fence);
                    continue;
                }
                Lease(entry, commands);
                if (fence > completed) ++m_Usage.m_OrderedReuses;
                ++m_Usage.m_Reuses;
                return entry->m_Resource.Get();
            }
            if (Reserve(bytes, queue, completed, reuseFence, desc.m_DebugName))
                break;
        }
        auto entry = Ant::MakeShared<Entry>();
        if constexpr (std::is_same_v<TDesc, RHI::BufferDesc>)
            entry->m_Resource = device.CreateBuffer(desc);
        else
            entry->m_Resource = device.CreateTexture(desc);
        if (!entry->m_Resource)
            throw std::runtime_error("RenderGraph transient RHI allocation failed: " + desc.m_DebugName);
        entry->m_Bytes = bytes;
        AddEntry(entry);
        Lease(entry, commands);
        return entry->m_Resource.Get();
    }

    RHI::IRHITransientHeap* RenderGraphTransientPool::AcquireHeap(RHI::IRHIDevice& device,
        RHI::IRHICommandList& commands, std::uint64_t bytes, std::uint64_t alignment, RHI::TransientHeapClass category)
    {
        if (m_Mode == RenderGraphTransientMode::Committed || !commands.SupportsSubmissionFenceNotifications())
            return {};
        CheckDevice(device);
        auto& queue = device.GetGraphicsQueue();
        while (true)
        {
            const auto completed = queue.GetCompletedFenceValue();
            auto reuseFence = InRecording;
            Ant::SharedPtr<Entry> best;
            for (const auto& entry : m_Entries)
            {
                const auto fence = entry->GetFenceValue();
                if (fence == InRecording || (fence > completed && m_BudgetPolicy == RenderGraphTransientBudgetPolicy::FailFast) ||
                    !entry->m_Heap || entry->m_Bytes < bytes || entry->m_Heap->GetClass() != category ||
                    entry->m_Heap->GetAlignment() < alignment)
                    continue;
                if (fence > completed)
                    reuseFence = std::min(reuseFence, fence);
                else if (!best || entry->m_Bytes < best->m_Bytes)
                    best = entry;
            }
            if (best)
            {
                Lease(best, commands);
                ++m_Usage.m_Reuses;
                ++m_Usage.m_HeapReuses;
                return best->m_Heap.Get();
            }
            if (Reserve(bytes, queue, completed, reuseFence, "placed heap"))
                break;
        }
        auto entry = Ant::MakeShared<Entry>();
        entry->m_Heap = device.CreateTransientHeap(bytes, alignment, category);
        if (!entry->m_Heap) throw std::runtime_error("RenderGraph could not allocate a placed heap");
        entry->m_Bytes = bytes;
        AddEntry(entry);
        Lease(entry, commands);
        ++m_Usage.m_HeapAllocations;
        return entry->m_Heap.Get();
    }

    RHI::IRHITexture* RenderGraphTransientPool::ReuseRecordedTexture(
        std::vector<RHI::IRHITexture*>& retired, const RHI::TextureDesc& desc) noexcept
    {
        for (auto& resource : retired)
        {
            if (!Compatible(resource->GetDesc(), desc)) continue;
            auto* texture = resource;
            resource = retired.back();
            retired.pop_back();
            ++m_Usage.m_Reuses;
            return texture;
        }
        return nullptr;
    }

    void RenderGraphTransientPool::CountPlacement(bool overlapsPredecessor) noexcept
    {
        ++m_Usage.m_PlacedResources;
        m_Usage.m_AliasBarriers += overlapsPredecessor ? 1u : 0u;
    }

    RHI::IRHIResource* RenderGraphTransientPool::Acquire(RHI::IRHIDevice& device,
        RHI::IRHICommandList& commands, const RHI::TextureDesc& desc)
    {
        return AcquireInternal(device, commands, desc);
    }

    RHI::IRHIResource* RenderGraphTransientPool::Acquire(RHI::IRHIDevice& device,
        RHI::IRHICommandList& commands, const RHI::BufferDesc& desc)
    {
        return AcquireInternal(device, commands, desc);
    }
}
