#pragma once

#include "D3D12Helpers.h"

#include "RHIFrame.h"
#include "RHIResource.h"
#include "MeshShaderLayout.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace Ant::D3D12
{
    constexpr std::uint64_t D3D12ConstantBufferAlignment = 256u;

    constexpr std::uint64_t AlignConstantBufferSize(std::uint64_t sizeInBytes) noexcept
    {
        return (sizeInBytes + D3D12ConstantBufferAlignment - 1u) &
            ~(D3D12ConstantBufferAlignment - 1u);
    }

    using D3D12MeshPrimitiveUniformConstants = Ant::Render::MeshPrimitiveShaderConstants;
    using D3D12MeshViewUniformConstants = Ant::Render::MeshViewShaderConstants;
    using D3D12ForwardLightUniformConstants = Ant::Render::ForwardLightShaderConstants;

    struct D3D12MeshUniformGpuBindings
    {
        D3D12_GPU_VIRTUAL_ADDRESS m_PrimitiveConstantBuffer = 0;
        D3D12_GPU_VIRTUAL_ADDRESS m_ViewConstantBuffer = 0;
        D3D12_GPU_VIRTUAL_ADDRESS m_ForwardLightConstantBuffer = 0;
        D3D12_GPU_VIRTUAL_ADDRESS m_SkinConstantBuffer = 0;
    };

    D3D12MeshPrimitiveUniformConstants MakeD3D12MeshPrimitiveUniformConstants(
        const Ant::RHI::MeshPrimitiveUniformData& uniformData);
    D3D12MeshViewUniformConstants MakeD3D12MeshViewUniformConstants(
        const Ant::RHI::MeshViewUniformData& uniformData);
    D3D12ForwardLightUniformConstants MakeD3D12ForwardLightUniformConstants(
        const Ant::RHI::MeshForwardLightUniformData& uniformData);

    class D3D12TransientUniformAllocator final
    {
    public:
        D3D12TransientUniformAllocator();
        ~D3D12TransientUniformAllocator();

        D3D12TransientUniformAllocator(const D3D12TransientUniformAllocator&) = delete;
        D3D12TransientUniformAllocator& operator=(const D3D12TransientUniformAllocator&) = delete;

        void Reset() noexcept;
        D3D12_GPU_VIRTUAL_ADDRESS Upload(
            ID3D12Device* device,
            const void* data,
            std::uint64_t sizeInBytes);

    private:
        struct UploadPage;

        std::vector<std::unique_ptr<UploadPage>> m_Pages;
        std::size_t m_CurrentPage = 0;
    };

    D3D12MeshUniformGpuBindings UploadMeshUniformData(
        ID3D12Device* device,
        D3D12TransientUniformAllocator& allocator,
        const Ant::RHI::MeshUniformData& uniformData,
        const Ant::RHI::MaterialBinding* material = nullptr);
}
