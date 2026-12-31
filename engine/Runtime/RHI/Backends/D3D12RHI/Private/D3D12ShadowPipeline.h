#pragma once

#include "D3D12Helpers.h"
#include "D3D12DrawBindings.h"
#include "RHIFrame.h"

namespace Ant::D3D12
{
    class D3D12Buffer;
    struct D3D12MeshUniformGpuBindings;

    enum class ShadowCoverage { Opaque, Constant, Textured, VirtualTextured };

    class D3D12ShadowPipeline final
    {
    public:
        [[nodiscard]] bool Matches(DXGI_FORMAT format, bool skinned, bool doubleSided,
            ShadowCoverage coverage, bool cameraDepth) const noexcept
        {
            return m_DepthFormat == format && m_bSkinned == skinned && m_bDoubleSided == doubleSided &&
                m_Coverage == coverage && m_bCameraDepth == cameraDepth;
        }
        D3D12ShadowPipeline(ID3D12Device* device, DXGI_FORMAT depthFormat, bool skinned,
                           bool doubleSided, ShadowCoverage coverage, bool cameraDepth,
                           D3D12PipelineCreationContext context = {});

        void Draw(
            ID3D12GraphicsCommandList& commands,
            const Ant::RHI::ViewportDesc& viewport,
            const Ant::RHI::DrawMeshDesc& draw,
            const D3D12MeshUniformGpuBindings& uniform,
            const D3D12Buffer& vertices,
            const D3D12Buffer& indices,
            D3D12_GPU_DESCRIPTOR_HANDLE alphaTexture, D3D12_GPU_DESCRIPTOR_HANDLE alphaSampler,
            ID3D12CommandSignature* signature, ID3D12Resource* arguments,
            std::uint64_t indirectOffset, std::uint32_t indirectCount, bool bindPipeline, D3D12DrawBindings& bindings) const;

    private:
        ComPtr<ID3D12RootSignature> m_RootSignature;
        ComPtr<ID3D12PipelineState> m_PipelineState;
        DXGI_FORMAT m_DepthFormat;
        bool m_bDoubleSided, m_bCameraDepth;
        bool m_bSkinned = false;
        ShadowCoverage m_Coverage = ShadowCoverage::Opaque;
    };
}
