#pragma once

#include "D3D12Helpers.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Ant::D3D12
{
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
