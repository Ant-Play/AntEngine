#pragma once

#include "D3D12Helpers.h"

#include "RHIFrame.h"

#include <cstddef>

namespace Ant::D3D12
{
    class D3D12Buffer;
    struct D3D12MeshUniformGpuBindings;
    class D3D12SwapChain;

    struct D3D12MeshPipelineKey
    {
        DXGI_FORMAT m_RenderTargetFormat = DXGI_FORMAT_UNKNOWN;
        DXGI_FORMAT m_DepthStencilFormat = DXGI_FORMAT_UNKNOWN;
        bool m_bDepthEnabled = false;
        bool m_bDepthWriteEnabled = false;
        D3D12_COMPARISON_FUNC m_DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;

        friend constexpr bool operator==(
            const D3D12MeshPipelineKey&,
            const D3D12MeshPipelineKey&) noexcept = default;
    };

    struct D3D12MeshPipelineKeyHash
    {
        std::size_t operator()(const D3D12MeshPipelineKey& key) const noexcept;
    };

    D3D12_DEPTH_STENCIL_DESC MakeD3D12DepthStencilStateDesc(
        const D3D12MeshPipelineKey& key) noexcept;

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
        D3D12MeshPipeline(ID3D12Device* device, const D3D12MeshPipelineKey& key);

        void DrawMesh(
            ID3D12GraphicsCommandList* commandList,
            std::uint32_t renderTargetWidth,
            std::uint32_t renderTargetHeight,
            const Ant::RHI::DrawMeshDesc& desc,
            const D3D12MeshUniformGpuBindings& uniformBindings,
            const D3D12Buffer& vertexBuffer,
            const D3D12Buffer& indexBuffer) const;

    private:
        D3D12MeshPipelineKey m_Key;
        ComPtr<ID3D12RootSignature> m_RootSignature;
        ComPtr<ID3D12PipelineState> m_PipelineState;
    };
}
