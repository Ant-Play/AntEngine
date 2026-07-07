#include "D3D12Pipeline.h"

#include "D3D12Buffer.h"
#include "D3D12MeshUniformUpload.h"
#include "D3D12Texture.h"

#include <d3dcompiler.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <functional>
#include <limits>
#include <stdexcept>
#include <string>
#include <sstream>

namespace Ant::D3D12
{
    namespace
    {
        std::string LoadBasePassShaderSource()
        {
            const std::string path = std::string(ANT_SHADER_SOURCE_DIR) + "/BasePass.ash";
            std::ifstream input(path);
            if (!input)
            {
                throw std::runtime_error("Failed to open base-pass shader source: " + path);
            }

            std::ostringstream stream;
            stream << input.rdbuf();
            return stream.str();
        }

        ComPtr<ID3DBlob> CompileShader(
            const std::string& source,
            const char* entryPoint,
            const char* target,
            const D3D_SHADER_MACRO* macros)
        {
            UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#if defined(_DEBUG)
            flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#endif

            ComPtr<ID3DBlob> shader;
            ComPtr<ID3DBlob> errors;
            const HRESULT result = D3DCompile(
                source.data(),
                source.size(),
                "BasePass.ash",
                macros,
                nullptr,
                entryPoint,
                target,
                flags,
                0,
                &shader,
                &errors);
            if (FAILED(result))
            {
                std::string message = "D3DCompile ";
                message += entryPoint;
                if (errors != nullptr)
                {
                    message += ": ";
                    message.append(
                        static_cast<const char*>(errors->GetBufferPointer()),
                        errors->GetBufferSize());
                }
                ThrowIfFailed(result, message.c_str());
            }

            return shader;
        }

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

        ComPtr<ID3D12RootSignature> CreateMeshRootSignature(ID3D12Device* device)
        {
            D3D12_DESCRIPTOR_RANGE albedoTextureRange{};
            albedoTextureRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
            albedoTextureRange.NumDescriptors = 1;
            albedoTextureRange.BaseShaderRegister = 0;
            albedoTextureRange.RegisterSpace = 0;
            albedoTextureRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

            std::array<D3D12_ROOT_PARAMETER, 4> rootParameters{};
            rootParameters[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            rootParameters[0].Descriptor.ShaderRegister = 0;
            rootParameters[0].Descriptor.RegisterSpace = 0;
            rootParameters[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;

            rootParameters[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            rootParameters[1].Descriptor.ShaderRegister = 1;
            rootParameters[1].Descriptor.RegisterSpace = 0;
            rootParameters[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

            rootParameters[2].ParameterType = D3D12_ROOT_PARAMETER_TYPE_CBV;
            rootParameters[2].Descriptor.ShaderRegister = 2;
            rootParameters[2].Descriptor.RegisterSpace = 0;
            rootParameters[2].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

            rootParameters[3].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            rootParameters[3].DescriptorTable.NumDescriptorRanges = 1;
            rootParameters[3].DescriptorTable.pDescriptorRanges = &albedoTextureRange;
            rootParameters[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

            D3D12_STATIC_SAMPLER_DESC albedoSampler{};
            albedoSampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            albedoSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            albedoSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            albedoSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            albedoSampler.MipLODBias = 0.0f;
            albedoSampler.MaxAnisotropy = 1;
            albedoSampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
            albedoSampler.BorderColor = D3D12_STATIC_BORDER_COLOR_OPAQUE_WHITE;
            albedoSampler.MinLOD = 0.0f;
            albedoSampler.MaxLOD = D3D12_FLOAT32_MAX;
            albedoSampler.ShaderRegister = 0;
            albedoSampler.RegisterSpace = 0;
            albedoSampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

            return CreateRootSignature(
                device,
                rootParameters.data(),
                static_cast<UINT>(rootParameters.size()),
                &albedoSampler,
                1,
                "Create mesh root signature");
        }

        D3D12_GRAPHICS_PIPELINE_STATE_DESC MakeBasePipelineDesc(
            ID3D12RootSignature* rootSignature,
            ID3DBlob* vertexShader,
            ID3DBlob* pixelShader,
            const D3D12MeshPipelineKey& key)
        {
            D3D12_GRAPHICS_PIPELINE_STATE_DESC pipelineDesc{};
            pipelineDesc.pRootSignature = rootSignature;
            pipelineDesc.VS = {vertexShader->GetBufferPointer(), vertexShader->GetBufferSize()};
            pipelineDesc.PS = {pixelShader->GetBufferPointer(), pixelShader->GetBufferSize()};
            pipelineDesc.BlendState.AlphaToCoverageEnable = FALSE;
            pipelineDesc.BlendState.IndependentBlendEnable = FALSE;
            const D3D12_RENDER_TARGET_BLEND_DESC defaultRenderTargetBlendDesc = {
                FALSE,
                FALSE,
                D3D12_BLEND_ONE,
                D3D12_BLEND_ZERO,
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
            pipelineDesc.RasterizerState.CullMode = D3D12_CULL_MODE_BACK;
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
        , m_RootSignature(CreateMeshRootSignature(device))
    {
        const std::string shaderSource = LoadBasePassShaderSource();
        const D3D_SHADER_MACRO macros[] = {
            {"ANT_TEXTURED_BASE_COLOR", key.m_bTextured ? "1" : "0"},
            {nullptr, nullptr},
        };
        const ComPtr<ID3DBlob> vertexShader = CompileShader(shaderSource, "VSMain", "vs_5_0", macros);
        const ComPtr<ID3DBlob> pixelShader = CompileShader(shaderSource, "PSMain", "ps_5_0", macros);

        const std::array<D3D12_INPUT_ELEMENT_DESC, 3> inputElements = {
            D3D12_INPUT_ELEMENT_DESC{
                "POSITION",
                0,
                DXGI_FORMAT_R32G32B32_FLOAT,
                0,
                0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
                0,
            },
            D3D12_INPUT_ELEMENT_DESC{
                "TEXCOORD",
                0,
                DXGI_FORMAT_R32G32_FLOAT,
                0,
                sizeof(float) * 3u,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
                0,
            },
            D3D12_INPUT_ELEMENT_DESC{
                "NORMAL",
                0,
                DXGI_FORMAT_R32G32B32_FLOAT,
                0,
                sizeof(float) * 5u,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
                0,
            },
        };

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pipelineDesc = MakeBasePipelineDesc(
            m_RootSignature.Get(),
            vertexShader.Get(),
            pixelShader.Get(),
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
            const Ant::RHI::MaterialBinding& materialBinding,
            const D3D12Buffer& vertexBuffer,
            const D3D12Buffer& indexBuffer) const
    {
        SetViewportAndScissor(commandList, viewportDesc);
        commandList->SetGraphicsRootSignature(m_RootSignature.Get());
        commandList->SetPipelineState(m_PipelineState.Get());
        commandList->SetGraphicsRootConstantBufferView(0, uniformBindings.m_PrimitiveConstantBuffer);
        commandList->SetGraphicsRootConstantBufferView(1, uniformBindings.m_ViewConstantBuffer);
        commandList->SetGraphicsRootConstantBufferView(2, uniformBindings.m_ForwardLightConstantBuffer);
        if (m_Key.m_bTextured)
        {
            const auto* srv = dynamic_cast<const D3D12ShaderResourceView*>(
                materialBinding.m_BaseColor.m_View);
            if (srv == nullptr || srv->GetGpuDescriptor().ptr == 0)
            {
                throw std::runtime_error("D3D12 textured mesh draw requires an albedo texture SRV");
            }

            commandList->SetGraphicsRootDescriptorTable(3, srv->GetGpuDescriptor());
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
