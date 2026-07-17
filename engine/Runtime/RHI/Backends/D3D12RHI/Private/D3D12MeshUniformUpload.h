#pragma once

#include "D3D12Helpers.h"

#include "RHIFrame.h"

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

    struct D3D12MeshPrimitiveUniformConstants
    {
        float m_LocalToWorld[16] = {};
        float m_NormalToWorld[16] = {};
        float m_PreviousLocalToWorld[16] = {};
        float m_BoundsOrigin[4] = {};
        float m_BoundsExtent[4] = {};
        float m_BoundsRadiusAndPadding[4] = {};
        float m_MaterialBaseColor[4] = {};
        std::uint32_t m_PrimitiveIds[4] = {};
    };

    struct D3D12MeshViewUniformConstants
    {
        float m_View[16] = {};
        float m_Projection[16] = {};
        float m_ViewProjection[16] = {};
        float m_PreviousViewProjection[16] = {};
        float m_CameraWorldPosition[4] = {};
        float m_ViewportSize[4] = {};
        float m_TemporalJitter[4] = {};
    };

    struct D3D12ForwardLightUniformConstants
    {
        float m_DirectionAndEnabled[4] = {};
        float m_ColorAndIntensity[4] = {};
    };

    struct D3D12MeshUniformGpuBindings
    {
        D3D12_GPU_VIRTUAL_ADDRESS m_PrimitiveConstantBuffer = 0;
        D3D12_GPU_VIRTUAL_ADDRESS m_ViewConstantBuffer = 0;
        D3D12_GPU_VIRTUAL_ADDRESS m_ForwardLightConstantBuffer = 0;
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
        const Ant::RHI::MeshUniformData& uniformData);
}
