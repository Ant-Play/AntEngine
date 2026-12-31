#include "D3D12Helpers.h"
#include "D3D12PipelineLibrary.h"
#include "Logging/Log.h"

#include <Windows.h>

#include <cstdint>
#include <chrono>
#include <limits>
#include <format>
#include <stdexcept>
#include <string>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogD3D12Pipeline, Log, VeryVerbose);

namespace Ant::D3D12
{
    namespace
    {
        template<class Create>
        HRESULT TracePipelineCreate(Create&& create, std::string_view type, std::string_view name,
            D3D12PipelineCreationContext context)
        {
            static const bool traceAll = GetEnvironmentVariableW(L"ANT_RHI_TRACE_PSO_CREATES", nullptr, 0) != 0;
            const auto start = std::chrono::steady_clock::now();
            const HRESULT result = create();
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
            if (traceAll || ms >= 5.0 || FAILED(result))
                ANT_LOG(LogD3D12Pipeline, Display, "D3D12 PSO type={} phase={} frame={} key={} ms={:.3f} hr=0x{:08X}",
                    type, context.m_Phase, context.m_Frame, name, ms, static_cast<std::uint32_t>(result));
            return result;
        }
    }

    HRESULT CreateGraphicsPipelineTimed(ID3D12Device& device, const D3D12_GRAPHICS_PIPELINE_STATE_DESC& desc,
        ComPtr<ID3D12PipelineState>& pipeline, std::string_view name, D3D12PipelineCreationContext context)
    {
        return TracePipelineCreate([&] {
            return context.m_Library ? context.m_Library->Graphics(device, desc, pipeline) :
                device.CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipeline));
        },
            "graphics", name, context);
    }

    HRESULT CreateComputePipelineTimed(ID3D12Device& device, const D3D12_COMPUTE_PIPELINE_STATE_DESC& desc,
        ComPtr<ID3D12PipelineState>& pipeline, std::string_view name, D3D12PipelineCreationContext context)
    {
        return TracePipelineCreate([&] {
            return context.m_Library ? context.m_Library->Compute(device, desc, pipeline) :
                device.CreateComputePipelineState(&desc, IID_PPV_ARGS(&pipeline));
        },
            "compute", name, context);
    }

    void ThrowIfFailed(HRESULT result, const char* operation)
    {
        if (SUCCEEDED(result))
        {
            return;
        }

        throw std::runtime_error(std::format("{} failed with HRESULT 0x{:08X}", operation,
                                             static_cast<std::uint32_t>(result)));
    }

    void SetD3D12DebugName(ID3D12Object& object, std::string_view name) noexcept
    {
        if (name.empty() || name.size() > std::numeric_limits<int>::max())
        {
            return;
        }
        RunCleanupNoThrow([&]()
        {
            const auto length = static_cast<int>(name.size());
            const int wideLength = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name.data(), length, nullptr, 0);
            if (wideLength > 0)
            {
                std::wstring wideName(static_cast<std::size_t>(wideLength), L'\0');
                if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name.data(), length, wideName.data(), wideLength) != 0)
                {
                    (void)object.SetName(wideName.c_str());
                }
            }
        });
    }

    bool SupportsShaderModel6(ID3D12Device* device) noexcept
    {
        D3D12_FEATURE_DATA_SHADER_MODEL model{D3D_SHADER_MODEL_6_0};
        return device && SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model,
            sizeof(model))) && model.HighestShaderModel >= D3D_SHADER_MODEL_6_0;
    }

    bool SupportsWaveOperations(ID3D12Device* device) noexcept
    {
        D3D12_FEATURE_DATA_D3D12_OPTIONS1 features{};
        return device && SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS1, &features,
            sizeof(features))) && features.WaveOps;
    }

    DXGI_FORMAT ToDxgiFormat(Ant::RHI::Format format) noexcept
    {
        switch (format)
        {
        case Ant::RHI::Format::B8G8R8A8Unorm:
            return DXGI_FORMAT_B8G8R8A8_UNORM;
        case Ant::RHI::Format::R8G8B8A8Unorm:
            return DXGI_FORMAT_R8G8B8A8_UNORM;
        case Ant::RHI::Format::R8G8B8A8Srgb:
            return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        case Ant::RHI::Format::R16G16B16A16Float:
            return DXGI_FORMAT_R16G16B16A16_FLOAT;
        case Ant::RHI::Format::R32G32B32A32Float:
            return DXGI_FORMAT_R32G32B32A32_FLOAT;
        case Ant::RHI::Format::D32Float:
            return DXGI_FORMAT_D32_FLOAT;
        case Ant::RHI::Format::D24UnormS8Uint:
            return DXGI_FORMAT_D24_UNORM_S8_UINT;
        default:
            return DXGI_FORMAT_UNKNOWN;
        }
    }

    std::string AdapterNameFromDescription(const DXGI_ADAPTER_DESC1& desc)
    {
        const int requiredSize = WideCharToMultiByte(
            CP_UTF8,
            0,
            desc.Description,
            -1,
            nullptr,
            0,
            nullptr,
            nullptr);
        if (requiredSize <= 1)
        {
            return "Unknown D3D12 Adapter";
        }

        std::string result(static_cast<std::size_t>(requiredSize - 1), '\0');
        WideCharToMultiByte(
            CP_UTF8,
            0,
            desc.Description,
            -1,
            result.data(),
            requiredSize,
            nullptr,
            nullptr);
        return result;
    }
}
