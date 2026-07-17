#include "D3D12RHI.h"

#include "D3D12Device.h"
#include "D3D12Texture.h"
#include "RHIBackend.h"

#include <stdexcept>

namespace Ant::D3D12
{
    Ant::UniquePtr<Ant::RHI::IRHIDevice> CreateD3D12Device(
        const Ant::RHI::DeviceDesc& desc)
    {
        return Ant::MakeUnique<D3D12Device>(desc);
    }

    D3D12TextureReadback ReadbackTexturePixels(Ant::RHI::IRHITexture& texture)
    {
        auto* d3d12Texture = dynamic_cast<D3D12Texture*>(&texture);
        if (d3d12Texture == nullptr)
        {
            throw std::invalid_argument("D3D12 texture readback requires a D3D12 texture");
        }
        return d3d12Texture->ReadbackPixels();
    }

    void RegisterD3D12Backend()
    {
        Ant::RHI::RegisterBackend(Ant::RHI::RHIBackendType::D3D12, &CreateD3D12Device);
    }
}
