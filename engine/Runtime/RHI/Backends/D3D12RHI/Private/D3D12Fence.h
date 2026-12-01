#pragma once

#include "D3D12Helpers.h"

#include "RHIResource.h"

#include <cstdint>

namespace Ant::D3D12
{
    class D3D12Fence final : public Ant::RHI::IRHIFence
    {
    public:
        explicit D3D12Fence(ID3D12Device* device);
        ~D3D12Fence() override;

        std::uint64_t GetCompletedValue() const override;
        void WaitForValue(std::uint64_t value) override;

        void ValidateCanSignal() const;
        std::uint64_t Signal(ID3D12CommandQueue* commandQueue);
        std::uint64_t GetLastSignaledValue() const noexcept;

    private:
        ComPtr<ID3D12Fence> m_Fence;
        HANDLE m_EventHandle = nullptr;
        std::uint64_t m_NextValue = 1;
        std::uint64_t m_LastSignaledValue = 0;
    };
}
