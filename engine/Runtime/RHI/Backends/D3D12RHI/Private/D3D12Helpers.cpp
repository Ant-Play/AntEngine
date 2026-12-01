#include "D3D12Helpers.h"

#include <Windows.h>

#include <limits>
#include <stdexcept>
#include <string>

namespace Ant::D3D12
{
    void ThrowIfFailed(HRESULT result, const char* operation)
    {
        if (SUCCEEDED(result))
        {
            return;
        }

        throw std::runtime_error(
            std::string(operation) + " failed with HRESULT 0x" + std::to_string(result));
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
