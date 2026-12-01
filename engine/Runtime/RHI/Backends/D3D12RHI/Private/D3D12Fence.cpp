#include "D3D12Fence.h"

#include <Windows.h>

#include <limits>
#include <stdexcept>

namespace Ant::D3D12
{
    D3D12Fence::D3D12Fence(ID3D12Device* device)
    {
        ThrowIfFailed(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&m_Fence)), "CreateFence");

        m_EventHandle = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (m_EventHandle == nullptr)
        {
            throw std::runtime_error("CreateEventW failed for D3D12 fence");
        }
    }

    D3D12Fence::~D3D12Fence()
    {
        if (m_EventHandle != nullptr)
        {
            CloseHandle(m_EventHandle);
            m_EventHandle = nullptr;
        }
    }

    std::uint64_t D3D12Fence::GetCompletedValue() const
    {
        return m_Fence->GetCompletedValue();
    }

    void D3D12Fence::WaitForValue(std::uint64_t value)
    {
        if (m_Fence->GetCompletedValue() >= value)
        {
            return;
        }

        ThrowIfFailed(m_Fence->SetEventOnCompletion(value, m_EventHandle), "SetEventOnCompletion");
        if (WaitForSingleObject(m_EventHandle, INFINITE) != WAIT_OBJECT_0)
        {
            throw std::runtime_error("WaitForSingleObject failed for D3D12 fence");
        }
    }

    void D3D12Fence::ValidateCanSignal() const
    {
        if (m_NextValue == std::numeric_limits<std::uint64_t>::max())
        {
            throw std::overflow_error("D3D12 fence values exhausted");
        }
    }

    std::uint64_t D3D12Fence::Signal(ID3D12CommandQueue* commandQueue)
    {
        ValidateCanSignal();
        const std::uint64_t value = m_NextValue;
        ThrowIfFailed(commandQueue->Signal(m_Fence.Get(), value), "Signal D3D12 fence");
        ++m_NextValue;
        m_LastSignaledValue = value;
        return value;
    }

    std::uint64_t D3D12Fence::GetLastSignaledValue() const noexcept
    {
        return m_LastSignaledValue;
    }
}
