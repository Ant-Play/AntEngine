#pragma once

#include "RHIFrame.h"

#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <string>

namespace Ant::D3D12
{
    template <typename T>
    using ComPtr = Microsoft::WRL::ComPtr<T>;

    template <typename Cleanup>
    void RunCleanupNoThrow(Cleanup&& cleanup) noexcept
    {
        try
        {
            cleanup();
        }
        catch (...)
        {
        }
    }

    void ThrowIfFailed(HRESULT result, const char* operation);
    DXGI_FORMAT ToDxgiFormat(Ant::RHI::Format format) noexcept;
    std::string AdapterNameFromDescription(const DXGI_ADAPTER_DESC1& desc);
}
