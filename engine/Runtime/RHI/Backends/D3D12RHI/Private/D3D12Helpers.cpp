#include "D3D12Helpers.h"

#include <Windows.h>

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

    DXGI_FORMAT ToDxgiFormat(Ant::RHI::Format format) noexcept
    {
        switch (format)
        {
        case Ant::RHI::Format::B8G8R8A8Unorm:
            return DXGI_FORMAT_B8G8R8A8_UNORM;
        case Ant::RHI::Format::R8G8B8A8Unorm:
            return DXGI_FORMAT_R8G8B8A8_UNORM;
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
