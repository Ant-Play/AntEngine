#pragma once

#include "D3D12Helpers.h"
#include "RHIFrame.h"

namespace Ant::D3D12
{
    class D3D12Buffer;
    struct D3D12MeshUniformGpuBindings;

    class D3D12ShadowPipeline final
    {
    public:
        D3D12ShadowPipeline(ID3D12Device* device, DXGI_FORMAT depthFormat, bool skinned);

        void Draw(
            ID3D12GraphicsCommandList& commands,
            const Ant::RHI::ViewportDesc& viewport,
            const Ant::RHI::DrawMeshDesc& draw,
            const D3D12MeshUniformGpuBindings& uniform,
            const D3D12Buffer& vertices,
            const D3D12Buffer& indices) const;

    private:
        ComPtr<ID3D12RootSignature> m_RootSignature;
        ComPtr<ID3D12PipelineState> m_PipelineState;
        bool m_bSkinned = false;
    };
}
