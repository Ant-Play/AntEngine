#pragma once

#include "D3D12Helpers.h"

#include "RHIDevice.h"

#include <array>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace Ant::D3D12
{
    // Only owned ID3D12Resource references enter this queue. Descriptors,
    // swapchain images, placed resources and arbitrary COM objects retain
    // their original lifetime rules. The graphics queue serializes Enqueue
    // and Retire. The worker never examines a fence or calls the queue.
    class D3D12ResourceReleaseQueue final
    {
    public:
        D3D12ResourceReleaseQueue();
        ~D3D12ResourceReleaseQueue();

        void Enqueue(const ComPtr<ID3D12Resource>& resource, std::uint64_t fence);
        void Retire(std::uint64_t completed);
        void WaitFor(std::uint64_t dispatched);
        [[nodiscard]] RHI::ResourceReleaseStats Stats() const noexcept;
        [[nodiscard]] std::size_t PendingCount() const noexcept;

    private:
        using Batch = std::vector<ComPtr<ID3D12Resource>>;
        struct Fenced
        {
            std::uint64_t m_Fence;
            Batch m_Resources;
        };
        void Run() noexcept;

        std::deque<Fenced> m_Pending;
        std::size_t m_FencedObjects = 0;
        mutable std::mutex m_Mutex;
        std::condition_variable m_Ready, m_Drained;
        // Two waiting batches plus one in flight. Fall back to inline
        // destruction under sustained pressure, never accumulate a backlog.
        std::array<Batch, 2> m_Work;
        std::size_t m_Read = 0, m_Count = 0;
        RHI::ResourceReleaseStats m_Stats;
        bool m_Stop = false;
        std::thread m_Worker;
    };

    class D3D12DeferredDeletionQueue final
    {
    public:
        void Enqueue(ComPtr<IUnknown> object, std::uint64_t fenceValue);
        void Retire(std::uint64_t completedFenceValue);
        void ReleaseAll() noexcept;
        std::size_t GetPendingObjectCount() const noexcept;

    private:
        struct PendingObject
        {
            ComPtr<IUnknown> m_Object;
            std::uint64_t m_FenceValue = 0;
        };

        std::vector<PendingObject> m_PendingObjects;
    };
}
