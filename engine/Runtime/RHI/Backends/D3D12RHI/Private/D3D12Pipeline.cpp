#include "D3D12Pipeline.h"

#include "D3D12Buffer.h"
#include "D3D12SwapChain.h"

#include <d3dcompiler.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>

namespace Ant::D3D12
{
    namespace
    {
        struct FirstLightVertex
        {
            float m_Position[3];
            float m_Color[4];
        };

        constexpr const char* FirstLightShaderSource = R"(
struct VSInput
{
    float3 Position : POSITION;
    float4 Color : COLOR0;
};

struct PSInput
{
    float4 Position : SV_POSITION;
    float4 Color : COLOR0;
};

PSInput VSMain(VSInput input)
{
    PSInput output;
    output.Position = float4(input.Position, 1.0f);
    output.Color = input.Color;
    return output;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    return input.Color;
}
)";

        constexpr const char* MeshShaderSource = R"(
cbuffer MeshTransformConstants : register(b0)
{
    row_major float4x4 LocalToWorld;
    row_major float4x4 ViewProjection;
};

struct VSInput
{
    float3 Position : POSITION;
};

struct PSInput
{
    float4 Position : SV_POSITION;
};

PSInput VSMain(VSInput input)
{
    PSInput output;
    output.Position = mul(mul(float4(input.Position, 1.0f), LocalToWorld), ViewProjection);
    return output;
}

float4 PSMain(PSInput input) : SV_TARGET
{
    return float4(1.0f, 0.85f, 0.25f, 1.0f);
}
)";

        ComPtr<ID3DBlob> CompileShader(
            const char* source,
            const char* entryPoint,
            const char* target)
        {
            UINT flags = D3DCOMPILE_ENABLE_STRICTNESS;
#if defined(_DEBUG)
            flags |= D3DCOMPILE_DEBUG | D3DCOMPILE_SKIP_OPTIMIZATION;
#endif

            ComPtr<ID3DBlob> shader;
            ComPtr<ID3DBlob> errors;
            const HRESULT result = D3DCompile(
                source,
                std::strlen(source),
                nullptr,
                nullptr,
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
            const char* debugName)
        {
            D3D12_ROOT_SIGNATURE_DESC rootSignatureDesc{};
            rootSignatureDesc.NumParameters = rootParameterCount;
            rootSignatureDesc.pParameters = rootParameters;
            rootSignatureDesc.NumStaticSamplers = 0;
            rootSignatureDesc.pStaticSamplers = nullptr;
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

        ComPtr<ID3D12RootSignature> CreateEmptyRootSignature(ID3D12Device* device)
        {
            return CreateRootSignature(device, nullptr, 0, "Create first-light root signature");
        }

        ComPtr<ID3D12RootSignature> CreateMeshRootSignature(ID3D12Device* device)
        {
            D3D12_ROOT_PARAMETER rootParameter{};
            rootParameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
            rootParameter.Constants.ShaderRegister = 0;
            rootParameter.Constants.RegisterSpace = 0;
            rootParameter.Constants.Num32BitValues = 32;
            rootParameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_VERTEX;

            return CreateRootSignature(device, &rootParameter, 1, "Create mesh root signature");
        }

        ComPtr<ID3D12Resource> CreateVertexBuffer(
            ID3D12Device* device,
            const std::array<FirstLightVertex, 3>& vertices)
        {
            const UINT64 vertexBufferSize = sizeof(FirstLightVertex) * vertices.size();

            D3D12_HEAP_PROPERTIES heapProperties{};
            heapProperties.Type = D3D12_HEAP_TYPE_UPLOAD;
            heapProperties.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
            heapProperties.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;
            heapProperties.CreationNodeMask = 1;
            heapProperties.VisibleNodeMask = 1;

            D3D12_RESOURCE_DESC resourceDesc{};
            resourceDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            resourceDesc.Alignment = 0;
            resourceDesc.Width = vertexBufferSize;
            resourceDesc.Height = 1;
            resourceDesc.DepthOrArraySize = 1;
            resourceDesc.MipLevels = 1;
            resourceDesc.Format = DXGI_FORMAT_UNKNOWN;
            resourceDesc.SampleDesc.Count = 1;
            resourceDesc.SampleDesc.Quality = 0;
            resourceDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            resourceDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

            ComPtr<ID3D12Resource> vertexBuffer;
            ThrowIfFailed(
                device->CreateCommittedResource(
                    &heapProperties,
                    D3D12_HEAP_FLAG_NONE,
                    &resourceDesc,
                    D3D12_RESOURCE_STATE_GENERIC_READ,
                    nullptr,
                    IID_PPV_ARGS(&vertexBuffer)),
                "Create first-light vertex buffer");

            void* mappedData = nullptr;
            D3D12_RANGE readRange{};
            ThrowIfFailed(
                vertexBuffer->Map(0, &readRange, &mappedData),
                "Map first-light vertex buffer");
            std::memcpy(mappedData, vertices.data(), static_cast<std::size_t>(vertexBufferSize));
            vertexBuffer->Unmap(0, nullptr);

            return vertexBuffer;
        }

        D3D12_GRAPHICS_PIPELINE_STATE_DESC MakeBasePipelineDesc(
            ID3D12RootSignature* rootSignature,
            ID3DBlob* vertexShader,
            ID3DBlob* pixelShader,
            DXGI_FORMAT renderTargetFormat)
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
            pipelineDesc.DepthStencilState.DepthEnable = FALSE;
            pipelineDesc.DepthStencilState.StencilEnable = FALSE;
            pipelineDesc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
            pipelineDesc.NumRenderTargets = 1;
            pipelineDesc.RTVFormats[0] = renderTargetFormat;
            pipelineDesc.SampleDesc.Count = 1;
            pipelineDesc.SampleDesc.Quality = 0;
            return pipelineDesc;
        }

        void SetViewportAndScissor(
            ID3D12GraphicsCommandList* commandList,
            std::uint32_t width,
            std::uint32_t height)
        {
            D3D12_VIEWPORT viewport{};
            viewport.TopLeftX = 0.0f;
            viewport.TopLeftY = 0.0f;
            viewport.Width = static_cast<float>(width);
            viewport.Height = static_cast<float>(height);
            viewport.MinDepth = 0.0f;
            viewport.MaxDepth = 1.0f;

            D3D12_RECT scissorRect{};
            scissorRect.left = 0;
            scissorRect.top = 0;
            scissorRect.right = static_cast<LONG>(width);
            scissorRect.bottom = static_cast<LONG>(height);

            commandList->RSSetViewports(1, &viewport);
            commandList->RSSetScissorRects(1, &scissorRect);
        }
    }

    D3D12Pipeline::D3D12Pipeline(ID3D12Device* device, DXGI_FORMAT renderTargetFormat)
        : m_RootSignature(CreateEmptyRootSignature(device))
    {
        const ComPtr<ID3DBlob> vertexShader = CompileShader(FirstLightShaderSource, "VSMain", "vs_5_0");
        const ComPtr<ID3DBlob> pixelShader = CompileShader(FirstLightShaderSource, "PSMain", "ps_5_0");

        const std::array<D3D12_INPUT_ELEMENT_DESC, 2> inputElements = {
            D3D12_INPUT_ELEMENT_DESC{
                "POSITION",
                0,
                DXGI_FORMAT_R32G32B32_FLOAT,
                0,
                offsetof(FirstLightVertex, m_Position),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
                0,
            },
            D3D12_INPUT_ELEMENT_DESC{
                "COLOR",
                0,
                DXGI_FORMAT_R32G32B32A32_FLOAT,
                0,
                offsetof(FirstLightVertex, m_Color),
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
                0,
            },
        };

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pipelineDesc = MakeBasePipelineDesc(
            m_RootSignature.Get(),
            vertexShader.Get(),
            pixelShader.Get(),
            renderTargetFormat);
        pipelineDesc.InputLayout = {inputElements.data(), static_cast<UINT>(inputElements.size())};

        ThrowIfFailed(
            device->CreateGraphicsPipelineState(&pipelineDesc, IID_PPV_ARGS(&m_PipelineState)),
            "Create first-light pipeline state");

        constexpr std::array<FirstLightVertex, 3> vertices = {
            FirstLightVertex{{0.0f, 0.55f, 0.0f}, {1.0f, 0.10f, 0.15f, 1.0f}},
            FirstLightVertex{{0.55f, -0.45f, 0.0f}, {0.10f, 0.85f, 0.35f, 1.0f}},
            FirstLightVertex{{-0.55f, -0.45f, 0.0f}, {0.15f, 0.35f, 1.0f, 1.0f}},
        };
        m_VertexBuffer = CreateVertexBuffer(device, vertices);
        m_VertexBufferView.BufferLocation = m_VertexBuffer->GetGPUVirtualAddress();
        m_VertexBufferView.SizeInBytes = static_cast<UINT>(sizeof(FirstLightVertex) * vertices.size());
        m_VertexBufferView.StrideInBytes = sizeof(FirstLightVertex);
    }

    void D3D12Pipeline::DrawTriangle(
        ID3D12GraphicsCommandList* commandList,
        const D3D12SwapChain& swapChain) const
    {
        SetViewportAndScissor(commandList, swapChain.GetWidth(), swapChain.GetHeight());
        commandList->SetGraphicsRootSignature(m_RootSignature.Get());
        commandList->SetPipelineState(m_PipelineState.Get());
        commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        commandList->IASetVertexBuffers(0, 1, &m_VertexBufferView);
        commandList->DrawInstanced(3, 1, 0, 0);
    }

    D3D12MeshPipeline::D3D12MeshPipeline(ID3D12Device* device, DXGI_FORMAT renderTargetFormat)
        : m_RootSignature(CreateMeshRootSignature(device))
    {
        const ComPtr<ID3DBlob> vertexShader = CompileShader(MeshShaderSource, "VSMain", "vs_5_0");
        const ComPtr<ID3DBlob> pixelShader = CompileShader(MeshShaderSource, "PSMain", "ps_5_0");

        const std::array<D3D12_INPUT_ELEMENT_DESC, 1> inputElements = {
            D3D12_INPUT_ELEMENT_DESC{
                "POSITION",
                0,
                DXGI_FORMAT_R32G32B32_FLOAT,
                0,
                0,
                D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA,
                0,
            },
        };

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pipelineDesc = MakeBasePipelineDesc(
            m_RootSignature.Get(),
            vertexShader.Get(),
            pixelShader.Get(),
            renderTargetFormat);
        pipelineDesc.InputLayout = {inputElements.data(), static_cast<UINT>(inputElements.size())};

        ThrowIfFailed(
            device->CreateGraphicsPipelineState(&pipelineDesc, IID_PPV_ARGS(&m_PipelineState)),
            "Create mesh pipeline state");
    }

    void D3D12MeshPipeline::DrawMesh(
        ID3D12GraphicsCommandList* commandList,
        std::uint32_t renderTargetWidth,
        std::uint32_t renderTargetHeight,
        const Ant::RHI::DrawMeshDesc& desc,
        const Ant::RHI::MeshTransformConstants& constants,
        const D3D12Buffer& vertexBuffer,
        const D3D12Buffer& indexBuffer) const
    {
        SetViewportAndScissor(commandList, renderTargetWidth, renderTargetHeight);
        commandList->SetGraphicsRootSignature(m_RootSignature.Get());
        commandList->SetPipelineState(m_PipelineState.Get());
        commandList->SetGraphicsRoot32BitConstants(0, 16, constants.m_LocalToWorld, 0);
        commandList->SetGraphicsRoot32BitConstants(0, 16, constants.m_ViewProjection, 16);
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
