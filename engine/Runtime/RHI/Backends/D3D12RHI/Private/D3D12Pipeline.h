#pragma once

#include "D3D12Helpers.h"

#include "RHIFrame.h"

namespace Ant::D3D12
{
    class D3D12Buffer;
    class D3D12SwapChain;

    class D3D12Pipeline final
    {
    public:
        D3D12Pipeline(ID3D12Device* device, DXGI_FORMAT renderTargetFormat);

        void DrawTriangle(
            ID3D12GraphicsCommandList* commandList,
            const D3D12SwapChain& swapChain) const;

    private:
        ComPtr<ID3D12RootSignature> m_RootSignature;
        ComPtr<ID3D12PipelineState> m_PipelineState;
        ComPtr<ID3D12Resource> m_VertexBuffer;
        D3D12_VERTEX_BUFFER_VIEW m_VertexBufferView{};
    };

    class D3D12MeshPipeline final
    {
    public:
        D3D12MeshPipeline(ID3D12Device* device, DXGI_FORMAT renderTargetFormat);

        void DrawMesh(
            ID3D12GraphicsCommandList* commandList,
            std::uint32_t renderTargetWidth,
            std::uint32_t renderTargetHeight,
            const Ant::RHI::DrawMeshDesc& desc,
            const Ant::RHI::MeshTransformConstants& constants,
            const D3D12Buffer& vertexBuffer,
            const D3D12Buffer& indexBuffer) const;

    private:
        ComPtr<ID3D12RootSignature> m_RootSignature;
        ComPtr<ID3D12PipelineState> m_PipelineState;
    };
}
