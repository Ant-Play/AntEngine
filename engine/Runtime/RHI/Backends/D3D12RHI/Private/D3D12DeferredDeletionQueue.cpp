#include "D3D12DeferredDeletionQueue.h"

#include <algorithm>

namespace Ant::D3D12
{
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
