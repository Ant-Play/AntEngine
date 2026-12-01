#include "D3D12ShadowPipeline.h"

#include "D3D12Buffer.h"
#include "D3D12MeshUniformUpload.h"
#include "MeshShaderLayout.h"
#include "ShaderArtifact.h"

#include <array>
#include <cmath>

namespace Ant::D3D12
{
    D3D12ShadowPipeline::D3D12ShadowPipeline(ID3D12Device* device, DXGI_FORMAT depthFormat, bool skinned)
        : m_bSkinned(skinned)
    {
        std::array<D3D12_ROOT_PARAMETER, 3> roots{};
        for (UINT index = 0; index < roots.size(); ++index)
        {
            roots[index].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            roots[index].Descriptor.ShaderRegister = index;
            roots[index].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        }
        roots[2].Descriptor.ShaderRegister = 3;
        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = skinned ? 3u : 2u;
        rootDesc.pParameters = roots.data();
        rootDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        ComPtr<ID3DBlob> signature;
        ThrowIfFailed(D3D12SerializeRootSignature(&rootDesc, D3D_ROOT_SIGNATURE_VERSION_1,
                                                   &signature, nullptr),
                      "Serialize D3D12 shadow depth root signature");
        ThrowIfFailed(device->CreateRootSignature(
                          0, signature->GetBufferPointer(), signature->GetBufferSize(),
                          IID_PPV_ARGS(&m_RootSignature)),
                      "Create D3D12 shadow depth root signature");

        using Ant::Render::BuiltinShader;
        using Ant::Render::PackedSkinnedMeshVertex;
        const auto vertexShader = Ant::Render::LoadBuiltinShaderBytecode(
            skinned ? BuiltinShader::SkinnedShadowVertex : BuiltinShader::ShadowVertex, SupportsShaderModel6(device));
        const std::array<D3D12_INPUT_ELEMENT_DESC, 3> elements{{
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"BLENDINDICES", 0, DXGI_FORMAT_R16G16B16A16_UINT, 0,
                static_cast<UINT>(offsetof(PackedSkinnedMeshVertex, m_Joints)),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
            {"BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0,
                static_cast<UINT>(offsetof(PackedSkinnedMeshVertex, m_Weights)),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0},
        }};
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
        pipeline.pRootSignature = m_RootSignature.Get();
        pipeline.VS = {vertexShader.data(), vertexShader.size()};
        pipeline.InputLayout = {elements.data(), skinned ? 3u : 1u};
        pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pipeline.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        pipeline.RasterizerState.DepthClipEnable = TRUE;
        pipeline.RasterizerState.SlopeScaledDepthBias = 1.0f;
        pipeline.DepthStencilState.DepthEnable = TRUE;
        pipeline.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        pipeline.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        pipeline.DepthStencilState.StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK;
        pipeline.DepthStencilState.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;
        pipeline.DepthStencilState.FrontFace = {
            D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS};
        pipeline.DepthStencilState.BackFace = pipeline.DepthStencilState.FrontFace;
        for (auto& target : pipeline.BlendState.RenderTarget)
        {
            target.SrcBlend = D3D12_BLEND_ONE;
            target.DestBlend = D3D12_BLEND_ZERO;
            target.BlendOp = D3D12_BLEND_OP_ADD;
            target.SrcBlendAlpha = D3D12_BLEND_ONE;
            target.DestBlendAlpha = D3D12_BLEND_ZERO;
            target.BlendOpAlpha = D3D12_BLEND_OP_ADD;
            target.LogicOp = D3D12_LOGIC_OP_NOOP;
            target.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        }
        pipeline.DSVFormat = depthFormat;
        pipeline.SampleMask = UINT_MAX;
        pipeline.SampleDesc.Count = 1;
        pipeline.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        ThrowIfFailed(device->CreateGraphicsPipelineState(&pipeline, IID_PPV_ARGS(&m_PipelineState)),
                      "Create D3D12 shadow depth PSO");
    }

    void D3D12ShadowPipeline::Draw(
        ID3D12GraphicsCommandList& commands,
        const Ant::RHI::ViewportDesc& viewport,
        const Ant::RHI::DrawMeshDesc& draw,
        const D3D12MeshUniformGpuBindings& uniform,
        const D3D12Buffer& vertices,
        const D3D12Buffer& indices) const
    {
        const D3D12_VIEWPORT nativeViewport{
            viewport.m_X, viewport.m_Y, viewport.m_Width, viewport.m_Height,
            viewport.m_MinDepth, viewport.m_MaxDepth};
        const D3D12_RECT scissor{
            static_cast<LONG>(std::floor(viewport.m_X)), static_cast<LONG>(std::floor(viewport.m_Y)),
            static_cast<LONG>(std::ceil(viewport.m_X + viewport.m_Width)),
            static_cast<LONG>(std::ceil(viewport.m_Y + viewport.m_Height))};
        const D3D12_VERTEX_BUFFER_VIEW vertexView{
            vertices.GetNativeResource()->GetGPUVirtualAddress(),
            static_cast<UINT>(vertices.GetDesc().m_SizeInBytes), draw.m_VertexStrideInBytes};
        const D3D12_INDEX_BUFFER_VIEW indexView{
            indices.GetNativeResource()->GetGPUVirtualAddress(),
            static_cast<UINT>(indices.GetDesc().m_SizeInBytes), DXGI_FORMAT_R32_UINT};

        commands.SetPipelineState(m_PipelineState.Get());
        commands.SetGraphicsRootSignature(m_RootSignature.Get());
        commands.SetGraphicsRootConstantBufferView(0, uniform.m_PrimitiveConstantBuffer);
        commands.SetGraphicsRootConstantBufferView(1, uniform.m_ViewConstantBuffer);
        if (m_bSkinned)
            commands.SetGraphicsRootConstantBufferView(2, uniform.m_SkinConstantBuffer);
        commands.RSSetViewports(1, &nativeViewport);
        commands.RSSetScissorRects(1, &scissor);
        commands.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        commands.IASetVertexBuffers(0, 1, &vertexView);
        commands.IASetIndexBuffer(&indexView);
        commands.DrawIndexedInstanced(draw.m_IndexCount, 1, draw.m_StartIndex, draw.m_BaseVertex, 0);
    }
}
