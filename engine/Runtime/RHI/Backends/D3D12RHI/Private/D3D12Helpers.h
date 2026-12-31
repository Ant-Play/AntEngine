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

    struct D3D12TransientPlacement
    {
        ComPtr<ID3D12Heap> m_Heap;
        std::uint64_t m_Offset = 0;
        std::uint64_t m_Size = 0;
    };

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
    class D3D12PipelineLibrary;
    void IdentifyPipelineRoot(ID3D12RootSignature&, ID3DBlob&) noexcept;
    struct D3D12PipelineCreationContext
    {
        std::string_view m_Phase = "create";
        std::uint64_t m_Frame = 0;
        D3D12PipelineLibrary* m_Library = nullptr;
    };
    HRESULT CreateGraphicsPipelineTimed(ID3D12Device&, const D3D12_GRAPHICS_PIPELINE_STATE_DESC&,
        ComPtr<ID3D12PipelineState>&, std::string_view name, D3D12PipelineCreationContext = {});
    HRESULT CreateComputePipelineTimed(ID3D12Device&, const D3D12_COMPUTE_PIPELINE_STATE_DESC&,
        ComPtr<ID3D12PipelineState>&, std::string_view name, D3D12PipelineCreationContext = {});
    void SetD3D12DebugName(ID3D12Object& object, std::string_view name) noexcept;
    DXGI_FORMAT ToDxgiFormat(Ant::RHI::Format format) noexcept;
    bool SupportsShaderModel6(ID3D12Device* device) noexcept;
    bool SupportsWaveOperations(ID3D12Device* device) noexcept;
    std::string AdapterNameFromDescription(const DXGI_ADAPTER_DESC1& desc);
}
