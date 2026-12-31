#include "D3D12ShadowPipeline.h"

#include "D3D12Buffer.h"
#include "D3D12MeshUniformUpload.h"
#include "MeshShaderLayout.h"
#include "ShaderArtifact.h"

#include <array>
#include <cmath>
#include <format>

namespace Ant::D3D12
{
    D3D12ShadowPipeline::D3D12ShadowPipeline(ID3D12Device* device, DXGI_FORMAT depthFormat, bool skinned,
        bool doubleSided, ShadowCoverage coverage, bool cameraDepth, D3D12PipelineCreationContext context)
        : m_DepthFormat(depthFormat), m_bDoubleSided(doubleSided), m_bCameraDepth(cameraDepth),
          m_bSkinned(skinned), m_Coverage(coverage)
    {
        std::array<D3D12_ROOT_PARAMETER, 5> roots{};
        UINT rootCount = skinned ? 3u : 2u;
        for (UINT index = 0; index < rootCount; ++index)
        {
            roots[index].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            roots[index].Descriptor.ShaderRegister = index;
            roots[index].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
        }
        if (skinned) roots[2].Descriptor.ShaderRegister = 3;
        if (coverage != ShadowCoverage::Opaque) roots[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
        const bool virtualTexture = coverage == ShadowCoverage::VirtualTextured;
        const bool textured = virtualTexture || coverage == ShadowCoverage::Textured;
        const std::array textureRanges{
            D3D12_DESCRIPTOR_RANGE{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0},
            D3D12_DESCRIPTOR_RANGE{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 10, 0, 1},
            D3D12_DESCRIPTOR_RANGE{D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 1, 2, 0, 3},
        };
        const D3D12_DESCRIPTOR_RANGE samplerRange{D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 1, 0, 0, 0};
        if (textured)
        {
            const std::array tables{
                D3D12_ROOT_DESCRIPTOR_TABLE{virtualTexture ? (cameraDepth ? 2u : 3u) : 1u,
                    textureRanges.data()},
                D3D12_ROOT_DESCRIPTOR_TABLE{1, &samplerRange},
            };
            for (const auto& table : tables)
            {
                auto& root = roots[rootCount++];
                root.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
                root.DescriptorTable = table;
                root.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            }
        }
        D3D12_ROOT_SIGNATURE_DESC rootDesc{};
        rootDesc.NumParameters = rootCount;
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
        IdentifyPipelineRoot(*m_RootSignature.Get(), *signature.Get());

        using Ant::Render::BuiltinShader;
        using Ant::Render::PackedSkinnedMeshVertex;
        using Ant::Render::PackedStaticMeshVertex;
        const bool sm6 = SupportsShaderModel6(device);
        const auto vertexShader = Ant::Render::LoadBuiltinShaderBytecode(
            textured ? (skinned ? BuiltinShader::SkinnedShadowAlphaVertex : BuiltinShader::ShadowAlphaVertex) :
                (skinned ? BuiltinShader::SkinnedShadowVertex : BuiltinShader::ShadowVertex), sm6);
        const auto pixelShader = coverage == ShadowCoverage::Opaque ? std::vector<std::uint8_t>{} :
            Ant::Render::LoadBuiltinShaderBytecode(virtualTexture ? (cameraDepth
            ? BuiltinShader::CameraDepthPixelVirtualTextured : BuiltinShader::ShadowPixelVirtualTextured) :
            textured ? BuiltinShader::ShadowPixelTextured : BuiltinShader::ShadowPixelConstant,
            sm6 && (!virtualTexture || cameraDepth || SupportsWaveOperations(device)));
        std::vector<D3D12_INPUT_ELEMENT_DESC> elements{{"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0,
            D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0}};
        if (textured)
            elements.push_back({"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0,
                static_cast<UINT>(offsetof(PackedStaticMeshVertex, m_UV)), D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
        if (skinned)
        {
            elements.push_back({"BLENDINDICES", 0, DXGI_FORMAT_R16G16B16A16_UINT, 0,
                static_cast<UINT>(offsetof(PackedSkinnedMeshVertex, m_Joints)),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
            elements.push_back({"BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0,
                static_cast<UINT>(offsetof(PackedSkinnedMeshVertex, m_Weights)),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
        }
        D3D12_GRAPHICS_PIPELINE_STATE_DESC pipeline{};
        pipeline.pRootSignature = m_RootSignature.Get();
        pipeline.VS = {vertexShader.data(), vertexShader.size()};
        pipeline.PS = {pixelShader.data(), pixelShader.size()};
        pipeline.InputLayout = {elements.data(), static_cast<UINT>(elements.size())};
        pipeline.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pipeline.RasterizerState.CullMode = doubleSided ? D3D12_CULL_MODE_NONE : D3D12_CULL_MODE_BACK;
        pipeline.RasterizerState.DepthClipEnable = TRUE;
        pipeline.RasterizerState.SlopeScaledDepthBias = cameraDepth ? D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS : 1.0f;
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
        const auto name = std::format("{}[ds={},skinned={},doubleSided={},coverage={}]",
            cameraDepth ? "CameraDepth" : "Shadow", static_cast<unsigned>(depthFormat), skinned, doubleSided,
            static_cast<unsigned>(coverage));
        ThrowIfFailed(CreateGraphicsPipelineTimed(*device, pipeline, m_PipelineState, name, context),
                      "Create D3D12 shadow depth PSO");
    }

    void D3D12ShadowPipeline::Draw(
        ID3D12GraphicsCommandList& commands,
        const Ant::RHI::ViewportDesc& viewport,
        const Ant::RHI::DrawMeshDesc& draw,
        const D3D12MeshUniformGpuBindings& uniform,
        const D3D12Buffer& vertices,
        const D3D12Buffer& indices,
        D3D12_GPU_DESCRIPTOR_HANDLE alphaTexture, D3D12_GPU_DESCRIPTOR_HANDLE alphaSampler,
        ID3D12CommandSignature* signature, ID3D12Resource* arguments,
        std::uint64_t indirectOffset, std::uint32_t indirectCount, bool bindPipeline, D3D12DrawBindings& bindings) const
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

        if (bindPipeline)
        {
            bindings.Invalidate();
            commands.SetPipelineState(m_PipelineState.Get());
            commands.SetGraphicsRootSignature(m_RootSignature.Get());
            commands.RSSetViewports(1, &nativeViewport);
            commands.RSSetScissorRects(1, &scissor);
            commands.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        }
        bindings.Constant(commands, 0, uniform.m_PrimitiveConstantBuffer);
        bindings.Constant(commands, 1, uniform.m_ViewConstantBuffer);
        if (m_bSkinned)
            bindings.Constant(commands, 2, uniform.m_SkinConstantBuffer);
        if (m_Coverage == ShadowCoverage::Textured || m_Coverage == ShadowCoverage::VirtualTextured)
        {
            const auto root = m_bSkinned ? 3u : 2u;
            bindings.Table(commands, root, alphaTexture);
            bindings.Table(commands, root + 1u, alphaSampler);
        }
        bindings.Geometry(commands, vertexView, indexView);
        if (signature)
            commands.ExecuteIndirect(signature, indirectCount, arguments, indirectOffset, nullptr, 0);
        else
            commands.DrawIndexedInstanced(draw.m_IndexCount, 1, draw.m_StartIndex, draw.m_BaseVertex, 0);
    }
}
