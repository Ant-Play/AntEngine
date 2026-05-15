#pragma once

#include <Ant/RHI/RHIFrame.h>

#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <string>

namespace Ant::D3D12
{
    template <typename T>
    using ComPtr = Microsoft::WRL::ComPtr<T>;

    void ThrowIfFailed(HRESULT result, const char* operation);
    DXGI_FORMAT ToDxgiFormat(Ant::RHI::Format format) noexcept;
    std::string AdapterNameFromDescription(const DXGI_ADAPTER_DESC1& desc);
}
