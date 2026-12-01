#pragma once

#include "RHIResource.h"

#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <string>
#include <string_view>

namespace Ant::D3D12
{
    template <typename T>
    using ComPtr = Microsoft::WRL::ComPtr<T>;

    class D3D12CommandList;

    struct D3D12ResourceAccessState
    {
        Ant::RHI::ResourceAccess m_Access = Ant::RHI::ResourceAccess::Unknown;
        D3D12_RESOURCE_STATES m_Native = D3D12_RESOURCE_STATE_COMMON;
        const D3D12CommandList* m_RecordingOwner = nullptr;
    };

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
    void SetD3D12DebugName(ID3D12Object& object, std::string_view name) noexcept;
    DXGI_FORMAT ToDxgiFormat(Ant::RHI::Format format) noexcept;
    bool SupportsShaderModel6(ID3D12Device* device) noexcept;
    std::string AdapterNameFromDescription(const DXGI_ADAPTER_DESC1& desc);
}
