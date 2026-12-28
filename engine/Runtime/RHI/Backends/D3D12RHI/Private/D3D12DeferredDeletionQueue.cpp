#include "D3D12DeferredDeletionQueue.h"

#include <algorithm>
#include <chrono>
#include <system_error>

namespace Ant::D3D12
{
    D3D12ResourceReleaseQueue::D3D12ResourceReleaseQueue()
    {
        wchar_t value[2]{};
        if (GetEnvironmentVariableW(L"ANT_D3D12_INLINE_RELEASE", value, 2) == 1 && value[0] == L'1')
            return;
        try
        {
            m_Worker = std::thread([this] { Run(); });
        }
        catch (const std::system_error&)
        {
            // Starting the optional worker must not prevent device creation.
        }
    }

    D3D12ResourceReleaseQueue::~D3D12ResourceReleaseQueue()
    {
        if (!m_Worker.joinable()) return;
        {
            std::lock_guard lock(m_Mutex);
            m_Stop = true;
        }
        m_Ready.notify_one();
        m_Worker.join();
    }

    void D3D12ResourceReleaseQueue::Enqueue(const ComPtr<ID3D12Resource>& resource, std::uint64_t fence)
    {
        if (!resource || !fence) return;
        if (m_Pending.empty() || m_Pending.back().m_Fence != fence)
            m_Pending.push_back({fence, {}});
        m_Pending.back().m_Resources.push_back(resource);
        ++m_FencedObjects;
    }

    void D3D12ResourceReleaseQueue::Retire(std::uint64_t completed)
    {
        while (!m_Pending.empty() && m_Pending.front().m_Fence <= completed)
        {
            auto& items = m_Pending.front().m_Resources;
            const auto count = items.size();
            m_FencedObjects -= count;
            bool posted = false;
            {
                std::lock_guard lock(m_Mutex);
                m_Stats.m_PeakBatch = std::max<std::uint64_t>(m_Stats.m_PeakBatch, count);
                if (m_Worker.joinable() && m_Count < m_Work.size() && count)
                {
                    m_Work[(m_Read + m_Count) % m_Work.size()].swap(items);
                    m_Stats.m_Dispatched += count;
                    ++m_Count;
                    posted = true;
                }
                else m_Stats.m_Inline += count;
            }
            m_Pending.pop_front();
            if (posted) m_Ready.notify_one();
        }
    }

    void D3D12ResourceReleaseQueue::Run() noexcept
    {
        Batch items;
        std::unique_lock lock(m_Mutex);
        for (;;)
        {
            m_Ready.wait(lock, [this] { return m_Stop || m_Count; });
            if (!m_Count) return;
            items.swap(m_Work[m_Read]);
            m_Read = (m_Read + 1) % m_Work.size();
            --m_Count;
            lock.unlock();
            const auto start = std::chrono::steady_clock::now();
            const auto count = items.size();
            items.clear();
            const auto time = std::chrono::steady_clock::now() - start;
            lock.lock();
            m_Stats.m_Completed += count;
            m_Stats.m_WorkerMilliseconds += std::chrono::duration<double, std::milli>(time).count();
            m_Drained.notify_all();
        }
    }

    void D3D12ResourceReleaseQueue::WaitFor(std::uint64_t dispatched)
    {
        std::unique_lock lock(m_Mutex);
        m_Drained.wait(lock, [&] { return m_Stats.m_Completed >= dispatched; });
    }

    RHI::ResourceReleaseStats D3D12ResourceReleaseQueue::Stats() const noexcept
    {
        std::lock_guard lock(m_Mutex);
        return m_Stats;
    }

    std::size_t D3D12ResourceReleaseQueue::PendingCount() const noexcept
    {
        const auto stats = Stats();
        return m_FencedObjects + static_cast<std::size_t>(stats.m_Dispatched - stats.m_Completed);
    }

    void D3D12DeferredDeletionQueue::Enqueue(
        ComPtr<IUnknown> object,
        std::uint64_t fenceValue)
    {
        if (object == nullptr)
        {
            return;
        }

        if (fenceValue == 0)
        {
            return;
        }

        m_PendingObjects.push_back(PendingObject{
            .m_Object = std::move(object),
            .m_FenceValue = fenceValue,
        });
    }

    void D3D12DeferredDeletionQueue::Retire(std::uint64_t completedFenceValue)
    {
        const auto newEnd = std::remove_if(
            m_PendingObjects.begin(),
            m_PendingObjects.end(),
            [completedFenceValue](const PendingObject& object)
            {
                return object.m_FenceValue <= completedFenceValue;
            });
        m_PendingObjects.erase(newEnd, m_PendingObjects.end());
    }

    void D3D12DeferredDeletionQueue::ReleaseAll() noexcept
    {
        m_PendingObjects.clear();
    }

    std::size_t D3D12DeferredDeletionQueue::GetPendingObjectCount() const noexcept
    {
        return m_PendingObjects.size();
    }
}
