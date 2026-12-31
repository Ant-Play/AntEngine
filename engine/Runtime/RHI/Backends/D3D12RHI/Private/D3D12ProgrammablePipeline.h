#pragma once

#include "D3D12FrameDescriptors.h"
#include "RHIProgrammable.h"

namespace Ant::D3D12
{
    class D3D12TransientUniformAllocator;
    class D3D12PipelineLibrary;

    class D3D12ProgrammablePipeline final : public RHI::IRHIPipeline
    {
    public:
        D3D12ProgrammablePipeline(ID3D12Device& device, const RHI::ComputePipelineDesc& desc,
            D3D12PipelineLibrary* library = nullptr);
        D3D12ProgrammablePipeline(ID3D12Device& device, const RHI::GraphicsPipelineDesc& desc,
            D3D12PipelineLibrary* library = nullptr);

        bool IsCompute() const noexcept override { return m_bCompute; }
        std::span<const RHI::ReflectedShaderBinding> GetBindings() const noexcept override { return m_Bindings; }
        std::string_view GetDebugName() const noexcept override { return m_Name; }
        ID3D12Device* GetDevice() const noexcept { return m_Device; }
        DXGI_FORMAT GetColorFormat() const noexcept { return m_ColorFormat; }
        DXGI_FORMAT GetDepthFormat() const noexcept { return m_DepthFormat; }
        std::uint32_t GetMinimumVertexStride() const noexcept { return m_MinimumVertexStride; }
        ID3D12CommandSignature* GetDrawSignature(bool indexed) const noexcept;
        void Retain(std::vector<ComPtr<IUnknown>>& objects, bool indirect, bool indexed) const;
        void Bind(ID3D12GraphicsCommandList& commands, std::span<const RHI::ShaderBinding> bindings,
                  D3D12FrameDescriptors& resources, D3D12FrameDescriptors& samplers,
                  D3D12TransientUniformAllocator& uniforms) const;

    private:
        void CreateRootSignature();
        void CreateDrawSignatures();

        ID3D12Device* m_Device;
        std::string m_Name;
        std::vector<RHI::ReflectedShaderBinding> m_Bindings;
        ComPtr<ID3D12RootSignature> m_Root;
        ComPtr<ID3D12PipelineState> m_Pipeline;
        ComPtr<ID3D12CommandSignature> m_Draw;
        ComPtr<ID3D12CommandSignature> m_DrawIndexed;
        DXGI_FORMAT m_ColorFormat = DXGI_FORMAT_UNKNOWN;
        DXGI_FORMAT m_DepthFormat = DXGI_FORMAT_UNKNOWN;
        std::uint32_t m_MinimumVertexStride = 0;
        bool m_bCompute;
    };
}
