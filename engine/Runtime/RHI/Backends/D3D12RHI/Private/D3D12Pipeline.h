#pragma once

#include "D3D12Helpers.h"
#include "D3D12DrawBindings.h"

#include "RHIFrame.h"
#include "RHIResource.h"

#include <cstddef>

namespace Ant::D3D12
{
    class D3D12Buffer;
    struct D3D12MeshUniformGpuBindings;

    enum class D3D12MeshVertexLayout
    {
        PackedStaticMesh,
        PackedSkinnedMesh,
        PackedInstancedMesh,
    };

    struct D3D12MeshPipelineKey
    {
        DXGI_FORMAT m_RenderTargetFormat = DXGI_FORMAT_UNKNOWN;
        DXGI_FORMAT m_DepthStencilFormat = DXGI_FORMAT_UNKNOWN;
        bool m_bDepthEnabled = false;
        bool m_bDepthWriteEnabled = false;
        bool m_bTextured = false;
        D3D12_COMPARISON_FUNC m_DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        D3D12_CULL_MODE m_CullMode = D3D12_CULL_MODE_BACK;
        D3D12MeshVertexLayout m_VertexLayout = D3D12MeshVertexLayout::PackedStaticMesh;
        bool m_bBlendEnabled = false;
        bool m_bVirtualTexture = false;
        bool m_bEarlyVirtualTextureDepth = false;
        bool m_bStandardSurface = false;
        bool m_bSurfaceTargets = false;
        bool m_bSurfaceResolve = false;
        bool m_bCountFragments = false;

        friend constexpr bool operator==(
            const D3D12MeshPipelineKey&,
            const D3D12MeshPipelineKey&) noexcept = default;
    };

    [[nodiscard]] constexpr bool CanUseEarlyVirtualTextureDepth(
        const D3D12MeshPipelineKey& key, bool alphaMasked, bool enabled) noexcept
    {
        return enabled && key.m_bVirtualTexture && key.m_bTextured && key.m_bDepthEnabled &&
            (key.m_bDepthWriteEnabled || key.m_DepthFunc == D3D12_COMPARISON_FUNC_EQUAL) &&
            !key.m_bBlendEnabled && !alphaMasked;
    }

    struct D3D12MeshPipelineKeyHash
    {
        std::size_t operator()(const D3D12MeshPipelineKey& key) const noexcept;
    };

    D3D12_DEPTH_STENCIL_DESC MakeD3D12DepthStencilStateDesc(
        const D3D12MeshPipelineKey& key) noexcept;

    class D3D12MeshPipeline final
    {
    public:
        [[nodiscard]] bool Matches(const D3D12MeshPipelineKey& key) const noexcept { return key == m_Key; }
        D3D12MeshPipeline(ID3D12Device* device, const D3D12MeshPipelineKey& key,
            D3D12PipelineCreationContext context = {});

        void Resolve(ID3D12GraphicsCommandList&, const Ant::RHI::ViewportDesc&, const D3D12MeshUniformGpuBindings&,
            D3D12_GPU_DESCRIPTOR_HANDLE lighting, D3D12_GPU_DESCRIPTOR_HANDLE surfaces, D3D12_GPU_VIRTUAL_ADDRESS materials) const;
        void DrawMesh(
            ID3D12GraphicsCommandList* commandList,
            const Ant::RHI::ViewportDesc& viewportDesc,
            const Ant::RHI::DrawMeshDesc& desc,
            const D3D12MeshUniformGpuBindings& uniformBindings,
            const Ant::RHI::MaterialBinding& materialBinding,
            const D3D12Buffer& vertexBuffer,
            const D3D12Buffer& indexBuffer,
            D3D12_GPU_DESCRIPTOR_HANDLE materialTextures,
            D3D12_GPU_DESCRIPTOR_HANDLE shadowMap,
            D3D12_GPU_DESCRIPTOR_HANDLE materialSampler,
            ID3D12CommandSignature* indirectSignature, ID3D12Resource* indirectArguments,
            std::uint64_t indirectOffset, std::uint32_t indirectCount, bool bindPipeline, D3D12DrawBindings& bindings) const;

    private:
        D3D12MeshPipelineKey m_Key;
        ComPtr<ID3D12RootSignature> m_RootSignature;
        ComPtr<ID3D12PipelineState> m_PipelineState;
    };

    class D3D12TonemapPipeline final
    {
    public:
        D3D12TonemapPipeline(ID3D12Device* device, DXGI_FORMAT format,
            D3D12PipelineCreationContext context = {});
        void Draw(ID3D12GraphicsCommandList& commands, const Ant::RHI::ViewportDesc& viewport,
                  D3D12_GPU_DESCRIPTOR_HANDLE sceneColor, const std::array<float, 4>& constants) const;

    private:
        ComPtr<ID3D12RootSignature> m_RootSignature;
        ComPtr<ID3D12PipelineState> m_PipelineState;
    };
}
