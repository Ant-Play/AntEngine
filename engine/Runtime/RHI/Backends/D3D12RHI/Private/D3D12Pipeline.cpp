#include "D3D12Pipeline.h"

#include "D3D12Buffer.h"
#include "D3D12MeshUniformUpload.h"
#include "MeshShaderLayout.h"
#include "ShaderArtifact.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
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

        ComPtr<ID3D12RootSignature> CreateMeshRootSignature(
            ID3D12Device* device, bool textured, bool skinned, bool virtualTexture, bool resolve)
        {
            const std::array lightingRanges{
            D3D12_DESCRIPTOR_RANGE{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 7, 3, 0, 0},
            D3D12_DESCRIPTOR_RANGE{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 2, 16, 0, 7},
        };
            const std::array materialRanges{
                D3D12_DESCRIPTOR_RANGE{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 3, 0, 0, 0},
                D3D12_DESCRIPTOR_RANGE{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 6, 10, 0, 3},
                D3D12_DESCRIPTOR_RANGE{D3D12_DESCRIPTOR_RANGE_TYPE_UAV, 3, 5, 0, 9},
            };
            const D3D12_DESCRIPTOR_RANGE materialSampler{D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 1, 0, 0, 0};
            std::array<D3D12_ROOT_PARAMETER, 7> rootParameters{};
            for (UINT index = 0; index < 3; ++index)
            {
                auto& parameter = rootParameters[index];
                parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
                parameter.Descriptor.ShaderRegister = index;
                parameter.ShaderVisibility = index == 2 ? D3D12_SHADER_VISIBILITY_PIXEL : D3D12_SHADER_VISIBILITY_ALL;
            }
            const std::array tables{
                D3D12_ROOT_DESCRIPTOR_TABLE{static_cast<UINT>(lightingRanges.size()), lightingRanges.data()},
                D3D12_ROOT_DESCRIPTOR_TABLE{virtualTexture ? static_cast<UINT>(materialRanges.size()) : 1u,
                    materialRanges.data()},
                D3D12_ROOT_DESCRIPTOR_TABLE{1, &materialSampler},
            };
            for (std::size_t index = 0; index < tables.size(); ++index)
            {
                auto& parameter = rootParameters[index + 3];
                parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
                parameter.DescriptorTable = tables[index];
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

            D3D12_STATIC_SAMPLER_DESC environmentSampler = shadowSampler;
            environmentSampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            environmentSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            environmentSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            environmentSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            environmentSampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
            environmentSampler.ShaderRegister = 2;
            const std::array samplers{shadowSampler, environmentSampler};
            UINT rootCount = textured ? 6u : 4u;
            const D3D12_DESCRIPTOR_RANGE surfaceInputs{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 5, 10, 0, 0};
            if (resolve)
            {
                auto& images = rootParameters[rootCount++];
                images = {};
                images.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
                images.DescriptorTable = {1, &surfaceInputs};
                images.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
                auto& materials = rootParameters[rootCount++];
                materials = {};
                materials.ParameterType = D3D12_ROOT_PARAMETER_TYPE_SRV;
                materials.Descriptor.ShaderRegister = 15;
                materials.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
            }
            if (skinned)
            {
                auto& parameter = rootParameters[rootCount++];
                parameter = {};
                parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
                parameter.Descriptor.ShaderRegister = 3;
                parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;
            }
            return CreateRootSignature(device, rootParameters.data(), rootCount,
                samplers.data(), static_cast<UINT>(samplers.size()), "Create mesh root signature");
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
                key.m_bBlendEnabled ? D3D12_BLEND_INV_SRC_ALPHA : D3D12_BLEND_ZERO,
                D3D12_BLEND_OP_ADD,
                D3D12_LOGIC_OP_NOOP,
                D3D12_COLOR_WRITE_ENABLE_ALL,
            };
            for (D3D12_RENDER_TARGET_BLEND_DESC& renderTargetBlendDesc : pipelineDesc.BlendState.RenderTarget)
            {
                renderTargetBlendDesc = defaultRenderTargetBlendDesc;
            }
            if (key.m_bCountFragments)
            {
                auto& blend=pipelineDesc.BlendState.RenderTarget[0];
                blend.BlendEnable=TRUE;
                blend.SrcBlend=D3D12_BLEND_ONE;
                blend.DestBlend=D3D12_BLEND_ONE;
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
            if (key.m_bSurfaceTargets)
            {
                pipelineDesc.NumRenderTargets = 5;
                pipelineDesc.BlendState.IndependentBlendEnable = TRUE;
                for (UINT slot = 1; slot < pipelineDesc.NumRenderTargets; ++slot)
                {
                    pipelineDesc.RTVFormats[slot] = DXGI_FORMAT_R32G32B32A32_FLOAT;
                    if (!key.m_bStandardSurface) pipelineDesc.BlendState.RenderTarget[slot].RenderTargetWriteMask = 0;
                }
            }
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
        combine(std::hash<bool>{}(key.m_bVirtualTexture));
        combine(std::hash<bool>{}(key.m_bEarlyVirtualTextureDepth));
        combine(std::hash<bool>{}(key.m_bStandardSurface));
        combine(std::hash<bool>{}(key.m_bSurfaceTargets));
        combine(std::hash<bool>{}(key.m_bSurfaceResolve));
        combine(std::hash<int>{}(static_cast<int>(key.m_DepthFunc)));
        combine(std::hash<int>{}(static_cast<int>(key.m_CullMode)));
        combine(std::hash<int>{}(static_cast<int>(key.m_VertexLayout)));
        combine(std::hash<bool>{}(key.m_bBlendEnabled));
        combine(std::hash<bool>{}(key.m_bCountFragments));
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

    D3D12MeshPipeline::D3D12MeshPipeline(ID3D12Device* device, const D3D12MeshPipelineKey& key,
        D3D12PipelineCreationContext context)
        : m_Key(key)
        , m_RootSignature(CreateMeshRootSignature(device, key.m_bTextured,
            key.m_VertexLayout != D3D12MeshVertexLayout::PackedStaticMesh, key.m_bVirtualTexture, key.m_bSurfaceResolve))
    {
        using Ant::Render::BuiltinShader;
        using Ant::Render::StaticMeshVertexElements;
        const bool skinned = key.m_VertexLayout == D3D12MeshVertexLayout::PackedSkinnedMesh;
        const bool instanced = key.m_VertexLayout == D3D12MeshVertexLayout::PackedInstancedMesh;
        const bool preferSm6 = SupportsShaderModel6(device);
        const auto vertexShader = Ant::Render::LoadBuiltinShaderBytecode(
            key.m_bSurfaceResolve ? BuiltinShader::TonemapVertex :
            instanced ? BuiltinShader::InstancedBasePassVertex :
            skinned ? BuiltinShader::SkinnedBasePassVertex : BuiltinShader::BasePassVertex, preferSm6);
        const auto pixelShader = Ant::Render::LoadBuiltinShaderBytecode(
            key.m_bSurfaceResolve ? BuiltinShader::SurfaceResolvePixel :
            key.m_bSurfaceTargets && key.m_bStandardSurface ?
                (key.m_bVirtualTexture ? BuiltinShader::SurfaceStoreVirtualPixel :
                 key.m_bTextured ? BuiltinShader::SurfaceStoreTexturedPixel : BuiltinShader::SurfaceStorePixel) :
            key.m_bBlendEnabled && !key.m_bVirtualTexture ?
                (key.m_bTextured ? BuiltinShader::ThinGlassTexturedPixel : BuiltinShader::ThinGlassPixel) :
            key.m_bStandardSurface ?
                (key.m_bVirtualTexture ? BuiltinShader::StandardVirtualSurfacePixel :
                 key.m_bTextured ? BuiltinShader::StandardTexturedSurfacePixel : BuiltinShader::StandardSurfacePixel) :
            key.m_bEarlyVirtualTextureDepth ? BuiltinShader::OpaqueVirtualTexturedBasePassPixel :
            key.m_bVirtualTexture ? BuiltinShader::VirtualTexturedBasePassPixel :
            key.m_bTextured ? BuiltinShader::TexturedBasePassPixel : BuiltinShader::BasePassPixel,
            preferSm6 && (!key.m_bVirtualTexture || SupportsWaveOperations(device)));

        constexpr std::array scalarFormats{DXGI_FORMAT_UNKNOWN, DXGI_FORMAT_R32_FLOAT,
            DXGI_FORMAT_R32G32_FLOAT, DXGI_FORMAT_R32G32B32_FLOAT, DXGI_FORMAT_R32G32B32A32_FLOAT};
        std::array<D3D12_INPUT_ELEMENT_DESC, StaticMeshVertexElements.size() + 2> inputElements{};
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
        using Ant::Render::PackedSkinnedMeshVertex;
        auto elementCount = static_cast<UINT>(StaticMeshVertexElements.size());
        if (skinned)
        {
            inputElements[elementCount++] = {"BLENDINDICES", 0, DXGI_FORMAT_R16G16B16A16_UINT, 0,
                static_cast<UINT>(offsetof(PackedSkinnedMeshVertex, m_Joints)),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
            inputElements[elementCount++] = {"BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0,
                static_cast<UINT>(offsetof(PackedSkinnedMeshVertex, m_Weights)),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0};
        }

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pipelineDesc = MakeBasePipelineDesc(
            m_RootSignature.Get(),
            vertexShader,
            pixelShader,
            m_Key);
        if (!key.m_bSurfaceResolve) pipelineDesc.InputLayout = {inputElements.data(), elementCount};

        const auto name = std::format("Mesh[rt={},ds={},depth={},write={},textured={},virtual={},cull={},skinned={},blend={},earlyVtDepth={},standard={},surfaces={},resolve={}]",
            static_cast<unsigned>(key.m_RenderTargetFormat), static_cast<unsigned>(key.m_DepthStencilFormat),
            key.m_bDepthEnabled, key.m_bDepthWriteEnabled, key.m_bTextured, key.m_bVirtualTexture,
            static_cast<unsigned>(key.m_CullMode), skinned, key.m_bBlendEnabled, key.m_bEarlyVirtualTextureDepth, key.m_bStandardSurface,
            key.m_bSurfaceTargets, key.m_bSurfaceResolve);
        ThrowIfFailed(CreateGraphicsPipelineTimed(*device, pipelineDesc, m_PipelineState, name, context),
            "Create mesh pipeline state");
    }

    void D3D12MeshPipeline::Resolve(ID3D12GraphicsCommandList& commands, const Ant::RHI::ViewportDesc& viewport,
        const D3D12MeshUniformGpuBindings& uniforms, D3D12_GPU_DESCRIPTOR_HANDLE lighting,
        D3D12_GPU_DESCRIPTOR_HANDLE surfaces, D3D12_GPU_VIRTUAL_ADDRESS materials) const
    {
        SetViewportAndScissor(&commands, viewport);
        commands.SetGraphicsRootSignature(m_RootSignature.Get());
        commands.SetPipelineState(m_PipelineState.Get());
        commands.SetGraphicsRootConstantBufferView(0, uniforms.m_PrimitiveConstantBuffer);
        commands.SetGraphicsRootConstantBufferView(1, uniforms.m_ViewConstantBuffer);
        commands.SetGraphicsRootConstantBufferView(2, uniforms.m_ForwardLightConstantBuffer);
        commands.SetGraphicsRootDescriptorTable(3, lighting);
        commands.SetGraphicsRootDescriptorTable(4, surfaces);
        commands.SetGraphicsRootShaderResourceView(5, materials);
        commands.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        commands.DrawInstanced(3, 1, 0, 0);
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
        D3D12_GPU_DESCRIPTOR_HANDLE materialSampler,
        ID3D12CommandSignature* indirectSignature, ID3D12Resource* indirectArguments,
        std::uint64_t indirectOffset, std::uint32_t indirectCount, bool bindPipeline) const
    {
        if (bindPipeline)
        {
            SetViewportAndScissor(commandList, viewportDesc);
            commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            commandList->SetGraphicsRootSignature(m_RootSignature.Get());
            commandList->SetPipelineState(m_PipelineState.Get());
        }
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
        if (m_Key.m_VertexLayout != D3D12MeshVertexLayout::PackedStaticMesh)
            commandList->SetGraphicsRootConstantBufferView(
                m_Key.m_bTextured ? 6u : 4u, uniformBindings.m_SkinConstantBuffer);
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
        if (indirectSignature)
        {
            commandList->ExecuteIndirect(indirectSignature, indirectCount, indirectArguments,
                indirectOffset, nullptr, 0);
            return;
        }
        commandList->DrawIndexedInstanced(
            desc.m_IndexCount,
            desc.m_InstanceCount,
            desc.m_StartIndex,
            desc.m_BaseVertex,
            0);
    }

    D3D12TonemapPipeline::D3D12TonemapPipeline(ID3D12Device* device, DXGI_FORMAT format,
        D3D12PipelineCreationContext context)
    {
        const D3D12_DESCRIPTOR_RANGE range{D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1, 0, 0, 0};
        std::array<D3D12_ROOT_PARAMETER, 2> root{};
        root[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        root[0].Constants.Num32BitValues = 4;
        root[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        root[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        root[1].DescriptorTable = {1, &range};
        root[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
        m_RootSignature = CreateRootSignature(device, root.data(), static_cast<UINT>(root.size()),
            nullptr, 0, "Create tonemap root signature");
        using Ant::Render::BuiltinShader;
        const bool preferSm6 = SupportsShaderModel6(device);
        const auto vertex = Ant::Render::LoadBuiltinShaderBytecode(BuiltinShader::TonemapVertex, preferSm6);
        const auto pixel = Ant::Render::LoadBuiltinShaderBytecode(BuiltinShader::TonemapPixel, preferSm6);
        const auto pipeline = MakeBasePipelineDesc(m_RootSignature.Get(), vertex, pixel,
            {.m_RenderTargetFormat = format, .m_CullMode = D3D12_CULL_MODE_NONE});
        const auto name = std::format("Tonemap[rt={}]", static_cast<unsigned>(format));
        ThrowIfFailed(CreateGraphicsPipelineTimed(*device, pipeline, m_PipelineState, name, context),
            "Create tonemap pipeline state");
    }

    void D3D12TonemapPipeline::Draw(ID3D12GraphicsCommandList& commands,
                                    const Ant::RHI::ViewportDesc& viewport,
                                    D3D12_GPU_DESCRIPTOR_HANDLE sceneColor,
                                    const std::array<float, 4>& constants) const
    {
        SetViewportAndScissor(&commands, viewport);
        commands.SetGraphicsRootSignature(m_RootSignature.Get());
        commands.SetPipelineState(m_PipelineState.Get());
        commands.SetGraphicsRoot32BitConstants(0, static_cast<UINT>(constants.size()), constants.data(), 0);
        commands.SetGraphicsRootDescriptorTable(1, sceneColor);
        commands.IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        commands.DrawInstanced(3, 1, 0, 0);
    }
}
