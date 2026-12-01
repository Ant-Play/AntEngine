#include "D3D12Pipeline.h"

#include "D3D12Buffer.h"
#include "D3D12MeshUniformUpload.h"
#include "MeshShaderLayout.h"
#include "ShaderArtifact.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>

namespace Ant::D3D12
{
    namespace
    {
        ComPtr<ID3D12RootSignature> CreateRootSignature(
            ID3D12Device* device,
            const D3D12_ROOT_PARAMETER* rootParameters,
            UINT rootParameterCount,
            const D3D12_STATIC_SAMPLER_DESC* staticSamplers,
            UINT staticSamplerCount,
            const char* debugName)
        {
            D3D12_ROOT_SIGNATURE_DESC rootSignatureDesc{};
            rootSignatureDesc.NumParameters = rootParameterCount;
            rootSignatureDesc.pParameters = rootParameters;
            rootSignatureDesc.NumStaticSamplers = staticSamplerCount;
            rootSignatureDesc.pStaticSamplers = staticSamplers;
            rootSignatureDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

            ComPtr<ID3DBlob> signature;
            ComPtr<ID3DBlob> errors;
            const HRESULT serializeResult = D3D12SerializeRootSignature(
                &rootSignatureDesc,
                D3D_ROOT_SIGNATURE_VERSION_1,
                &signature,
                &errors);
            if (FAILED(serializeResult))
            {
                std::string message = "Serialize root signature";
                if (debugName != nullptr)
                {
                    message += " ";
                    message += debugName;
                }
                if (errors != nullptr)
                {
                    message += ": ";
                    message.append(
                        static_cast<const char*>(errors->GetBufferPointer()),
                        errors->GetBufferSize());
                }
                ThrowIfFailed(serializeResult, message.c_str());
            }

            ComPtr<ID3D12RootSignature> rootSignature;
            ThrowIfFailed(
                device->CreateRootSignature(
                    0,
                    signature->GetBufferPointer(),
                    signature->GetBufferSize(),
                    IID_PPV_ARGS(&rootSignature)),
                debugName);
            return rootSignature;
        }

        ComPtr<ID3D12RootSignature> CreateMeshRootSignature(ID3D12Device* device, bool textured)
        {
            const std::array ranges{
                D3D12_DESCRIPTOR_RANGE{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 3, 0, 0},
                D3D12_DESCRIPTOR_RANGE{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 0, 0, 0},
                D3D12_DESCRIPTOR_RANGE{D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 1, 0, 0, 0},
            };
            std::array<D3D12_ROOT_PARAMETER, 6> rootParameters{};
            for (UINT index = 0; index < 3; ++index)
            {
                auto& parameter = rootParameters[index];
                parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
                parameter.Descriptor.ShaderRegister = index;
                parameter.ShaderVisibility = index == 2 ? D3D12_SHADER_VISIBILITY_PIXEL : D3D12_SHADER_VISIBILITY_ALL;
            }
            for (std::size_t index = 0; index < ranges.size(); ++index)
            {
                auto& parameter = rootParameters[index + 3];
                parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
                parameter.DescriptorTable.NumDescriptorRanges = 1;
                parameter.DescriptorTable.pDescriptorRanges = &ranges[index];
                parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            }

            D3D12_STATIC_SAMPLER_DESC shadowSampler{};
            shadowSampler.Filter = D3D12_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
            shadowSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
            shadowSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
            shadowSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_BORDER;
            shadowSampler.MaxAnisotropy = 1;
            shadowSampler.ComparisonFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
            shadowSampler.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
            shadowSampler.MaxLOD = D3D12_FLOAT32_MAX;
            shadowSampler.ShaderRegister = 1;
            shadowSampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

            return CreateRootSignature(device, rootParameters.data(), textured ? 6u : 4u,
                &shadowSampler, 1, "Create mesh root signature");
        }

        D3D12_GRAPHICS_PIPELINE_STATE_DESC MakeBasePipelineDesc(
            ID3D12RootSignature* rootSignature,
            const std::vector<std::uint8_t>& vertexShader,
            const std::vector<std::uint8_t>& pixelShader,
            const D3D12MeshPipelineKey& key)
        {
            D3D12_GRAPHICS_PIPELINE_STATE_DESC pipelineDesc{};
            pipelineDesc.pRootSignature = rootSignature;
            pipelineDesc.VS = {vertexShader.data(), vertexShader.size()};
            pipelineDesc.PS = {pixelShader.data(), pixelShader.size()};
            pipelineDesc.BlendState.AlphaToCoverageEnable = FALSE;
            pipelineDesc.BlendState.IndependentBlendEnable = FALSE;
            const D3D12_RENDER_TARGET_BLEND_DESC defaultRenderTargetBlendDesc = {
                key.m_bBlendEnabled ? TRUE : FALSE,
                FALSE,
                key.m_bBlendEnabled ? D3D12_BLEND_SRC_ALPHA : D3D12_BLEND_ONE,
                key.m_bBlendEnabled ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_ZERO,
                D3D12_BLEND_OP_ADD,
                D3D12_BLEND_ONE,
                D3D12_BLEND_ZERO,
                D3D12_BLEND_OP_ADD,
                D3D12_LOGIC_OP_NOOP,
                D3D12_COLOR_WRITE_ENABLE_ALL,
            };
            for (D3D12_RENDER_TARGET_BLEND_DESC& renderTargetBlendDesc : pipelineDesc.BlendState.RenderTarget)
            {
                renderTargetBlendDesc = defaultRenderTargetBlendDesc;
            }
            pipelineDesc.SampleMask = std::numeric_limits<UINT>::max();
            pipelineDesc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
            pipelineDesc.RasterizerState.CullMode = key.m_CullMode;
            pipelineDesc.RasterizerState.FrontCounterClockwise = FALSE;
            pipelineDesc.RasterizerState.DepthBias = D3D12_DEFAULT_DEPTH_BIAS;
            pipelineDesc.RasterizerState.DepthBiasClamp = D3D12_DEFAULT_DEPTH_BIAS_CLAMP;
            pipelineDesc.RasterizerState.SlopeScaledDepthBias = D3D12_DEFAULT_SLOPE_SCALED_DEPTH_BIAS;
            pipelineDesc.RasterizerState.DepthClipEnable = TRUE;
            pipelineDesc.RasterizerState.MultisampleEnable = FALSE;
            pipelineDesc.RasterizerState.AntialiasedLineEnable = FALSE;
            pipelineDesc.RasterizerState.ForcedSampleCount = 0;
            pipelineDesc.RasterizerState.ConservativeRaster = D3D12_CONSERVATIVE_RASTERIZATION_MODE_OFF;
            pipelineDesc.DepthStencilState = MakeD3D12DepthStencilStateDesc(key);
            pipelineDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            pipelineDesc.NumRenderTargets = 1;
            pipelineDesc.RTVFormats[0] = key.m_RenderTargetFormat;
            pipelineDesc.DSVFormat = key.m_bDepthEnabled ? key.m_DepthStencilFormat : DXGI_FORMAT_UNKNOWN;
            pipelineDesc.SampleDesc.Count = 1;
            pipelineDesc.SampleDesc.Quality = 0;
            return pipelineDesc;
        }

        void SetViewportAndScissor(
            ID3D12GraphicsCommandList* commandList,
            const Ant::RHI::ViewportDesc& viewportDesc)
        {
            D3D12_VIEWPORT viewport{};
            viewport.TopLeftX = viewportDesc.m_X;
            viewport.TopLeftY = viewportDesc.m_Y;
            viewport.Width = viewportDesc.m_Width;
            viewport.Height = viewportDesc.m_Height;
            viewport.MinDepth = viewportDesc.m_MinDepth;
            viewport.MaxDepth = viewportDesc.m_MaxDepth;

            D3D12_RECT scissorRect{};
            scissorRect.left = static_cast<LONG>(viewportDesc.m_X);
            scissorRect.top = static_cast<LONG>(viewportDesc.m_Y);
            scissorRect.right = static_cast<LONG>(viewportDesc.m_X + viewportDesc.m_Width);
            scissorRect.bottom = static_cast<LONG>(viewportDesc.m_Y + viewportDesc.m_Height);

            commandList->RSSetViewports(1, &viewport);
            commandList->RSSetScissorRects(1, &scissorRect);
        }
    }

    std::size_t D3D12MeshPipelineKeyHash::operator()(
        const D3D12MeshPipelineKey& key) const noexcept
    {
        std::size_t seed = 0;
        const auto combine = [&seed](std::size_t value)
        {
            seed ^= value + 0x9e3779b97f4a7c15ull + (seed << 6u) + (seed >> 2u);
        };

        combine(std::hash<int>{}(static_cast<int>(key.m_RenderTargetFormat)));
        combine(std::hash<int>{}(static_cast<int>(key.m_DepthStencilFormat)));
        combine(std::hash<bool>{}(key.m_bDepthEnabled));
        combine(std::hash<bool>{}(key.m_bDepthWriteEnabled));
        combine(std::hash<bool>{}(key.m_bTextured));
        combine(std::hash<int>{}(static_cast<int>(key.m_DepthFunc)));
        combine(std::hash<int>{}(static_cast<int>(key.m_CullMode)));
        combine(std::hash<int>{}(static_cast<int>(key.m_VertexLayout)));
        combine(std::hash<bool>{}(key.m_bBlendEnabled));
        return seed;
    }

    D3D12_DEPTH_STENCIL_DESC MakeD3D12DepthStencilStateDesc(
        const D3D12MeshPipelineKey& key) noexcept
    {
        D3D12_DEPTH_STENCIL_DESC desc{};
        desc.DepthEnable = key.m_bDepthEnabled ? TRUE : FALSE;
        desc.DepthWriteMask = key.m_bDepthEnabled && key.m_bDepthWriteEnabled
            ? D3D12_DEPTH_WRITE_MASK_ALL
            : D3D12_DEPTH_WRITE_MASK_ZERO;
        desc.DepthFunc = key.m_DepthFunc;
        desc.StencilEnable = FALSE;
        desc.StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK;
        desc.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;
        desc.FrontFace.StencilFailOp = D3D12_STENCIL_OP_KEEP;
        desc.FrontFace.StencilDepthFailOp = D3D12_STENCIL_OP_KEEP;
        desc.FrontFace.StencilPassOp = D3D12_STENCIL_OP_KEEP;
        desc.FrontFace.StencilFunc = D3D12_COMPARISON_FUNC_ALWAYS;
        desc.BackFace = desc.FrontFace;
        return desc;
    }

    D3D12MeshPipeline::D3D12MeshPipeline(ID3D12Device* device, const D3D12MeshPipelineKey& key)
        : m_Key(key)
        , m_RootSignature(CreateMeshRootSignature(device, key.m_bTextured))
    {
        using Ant::Render::BuiltinShader;
        using Ant::Render::StaticMeshVertexElements;
        if (key.m_VertexLayout != D3D12MeshVertexLayout::PackedStaticMesh)
        {
            throw std::runtime_error("unsupported D3D12 mesh vertex layout");
        }
        const auto vertexShader = Ant::Render::LoadBuiltinShaderBytecode(BuiltinShader::BasePassVertex);
        const auto pixelShader = Ant::Render::LoadBuiltinShaderBytecode(
            key.m_bTextured ? BuiltinShader::TexturedBasePassPixel : BuiltinShader::BasePassPixel);

        constexpr std::array scalarFormats{DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_R32_FLOAT,
            DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32B32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT};
        std::array<D3D12_INPUT_ELEMENT_DESC, StaticMeshVertexElements.size()> inputElements{};
        for (std::size_t index = 0; index < StaticMeshVertexElements.size(); ++index)
        {
            const auto& element = StaticMeshVertexElements[index];
            inputElements[index] = D3D12_INPUT_ELEMENT_DESC{
                .SemanticName = element.m_Semantic,
                .Format = scalarFormats.at(element.m_Components),
                .AlignedByteOffset = static_cast<UINT>(element.m_Offset),
                .InputSlotClass = D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
            };
        }

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pipelineDesc = MakeBasePipelineDesc(
            m_RootSignature.Get(),
            vertexShader,
            pixelShader,
            m_Key);
        pipelineDesc.InputLayout = {inputElements.data(), static_cast<UINT>(inputElements.size())};

        ThrowIfFailed(
            device->CreateGraphicsPipelineState(&pipelineDesc, IID_PPV_ARGS(&m_PipelineState)),
            "Create mesh pipeline state");
    }

    void D3D12MeshPipeline::DrawMesh(
        ID3D12GraphicsCommandList* commandList,
        const Ant::RHI::ViewportDesc& viewportDesc,
        const Ant::RHI::DrawMeshDesc& desc,
        const D3D12MeshUniformGpuBindings& uniformBindings,
        const Ant::RHI::MaterialBinding&,
        const D3D12Buffer& vertexBuffer,
        const D3D12Buffer& indexBuffer,
        D3D12_GPU_DESCRIPTOR_HANDLE materialTextures,
        D3D12_GPU_DESCRIPTOR_HANDLE shadowMap,
        D3D12_GPU_DESCRIPTOR_HANDLE materialSampler) const
    {
        SetViewportAndScissor(commandList, viewportDesc);
        commandList->SetGraphicsRootSignature(m_RootSignature.Get());
        commandList->SetPipelineState(m_PipelineState.Get());
        commandList->SetGraphicsRootConstantBufferView(0, uniformBindings.m_PrimitiveConstantBuffer);
        commandList->SetGraphicsRootConstantBufferView(1, uniformBindings.m_ViewConstantBuffer);
        commandList->SetGraphicsRootConstantBufferView(2, uniformBindings.m_ForwardLightConstantBuffer);
        if (shadowMap.ptr == 0 || (m_Key.m_bTextured && (materialTextures.ptr == 0 || materialSampler.ptr == 0)))
        {
            throw std::runtime_error("D3D12 mesh draw is missing the reflected shader descriptor tables");
        }
        commandList->SetGraphicsRootDescriptorTable(3, shadowMap);
        if (m_Key.m_bTextured)
        {
            commandList->SetGraphicsRootDescriptorTable(4, materialTextures);
            commandList->SetGraphicsRootDescriptorTable(5, materialSampler);
        }
        commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        const D3D12_VERTEX_BUFFER_VIEW vertexBufferView{
            .BufferLocation = vertexBuffer.GetNativeResource()->GetGPUVirtualAddress(),
            .SizeInBytes = static_cast<UINT>(vertexBuffer.GetDesc().m_SizeInBytes),
            .StrideInBytes = desc.m_VertexStrideInBytes,
        };
        const D3D12_INDEX_BUFFER_VIEW indexBufferView{
            .BufferLocation = indexBuffer.GetNativeResource()->GetGPUVirtualAddress(),
            .SizeInBytes = static_cast<UINT>(indexBuffer.GetDesc().m_SizeInBytes),
            .Format = DXGI_FORMAT_R32_UINT,
        };

        commandList->IASetVertexBuffers(0, 1, &vertexBufferView);
        commandList->IASetIndexBuffer(&indexBufferView);
        commandList->DrawIndexedInstanced(
            desc.m_IndexCount,
            1,
            desc.m_StartIndex,
            desc.m_BaseVertex,
            0);
    }
}
