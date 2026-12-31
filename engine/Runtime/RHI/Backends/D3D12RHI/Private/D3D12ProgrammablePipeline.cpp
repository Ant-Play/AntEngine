#include "D3D12ProgrammablePipeline.h"

#include "D3D12Buffer.h"
#include "D3D12MeshUniformUpload.h"
#include "D3D12Texture.h"

#include <array>
#include <d3d12sdklayers.h>
#include <cstring>
#include <stdexcept>

namespace Ant::D3D12
{
    using namespace RHI;

    namespace
    {
        void CheckProgram(ID3D12Device& device, HRESULT status, const std::string& name)
        {
            if (SUCCEEDED(status)) return;
            std::string operation = "Create programmable pipeline '" + name + "'";
            ComPtr<ID3D12InfoQueue> messages;
            if (SUCCEEDED(device.QueryInterface(IID_PPV_ARGS(&messages))))
            {
                for (auto index = messages->GetNumStoredMessagesAllowedByRetrievalFilter(); index > 0; --index)
                {
                    SIZE_T length{};
                    if (FAILED(messages->GetMessage(index - 1, nullptr, &length)) || length < sizeof(D3D12_MESSAGE)) continue;
                    std::vector<std::byte> storage(length);
                    auto* message = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
                    if (SUCCEEDED(messages->GetMessage(index - 1, message, &length)) && message->pDescription &&
                        (message->Severity == D3D12_MESSAGE_SEVERITY_ERROR || message->Severity == D3D12_MESSAGE_SEVERITY_CORRUPTION))
                    {
                        operation += " [" + std::to_string(message->ID) + "] " + message->pDescription;
                        break;
                    }
                }
            }
            ThrowIfFailed(status, operation.c_str());
        }

        D3D12_SHADER_BYTECODE NativeBytecode(ShaderBytecode shader)
        {
            return {shader.m_Bytes.data(), shader.m_Bytes.size()};
        }

        D3D12_DESCRIPTOR_RANGE_TYPE GetRangeType(ShaderResourceKind kind)
        {
            if (kind == ShaderResourceKind::Constants) return D3D12_DESCRIPTOR_RANGE_TYPE_CBV;
            if (kind == ShaderResourceKind::Sampler) return D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER;
            if (GetBindingAccess(kind) == ResourceAccess::UnorderedAccess) return D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
            return D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        }

        D3D12_SHADER_VISIBILITY GetVisibility(ShaderStage stage)
        {
            if (stage == ShaderStage::Vertex) return D3D12_SHADER_VISIBILITY_VERTEX;
            if (stage == ShaderStage::Pixel) return D3D12_SHADER_VISIBILITY_PIXEL;
            return D3D12_SHADER_VISIBILITY_ALL;
        }

        std::pair<DXGI_FORMAT, std::uint32_t> GetVertexFormat(VertexElementFormat format)
        {
            switch (format)
            {
            case VertexElementFormat::Float: return {DXGI_FORMAT_R32_FLOAT, 4};
            case VertexElementFormat::Float2: return {DXGI_FORMAT_R32G32_FLOAT, 8};
            case VertexElementFormat::Float3: return {DXGI_FORMAT_R32G32B32_FLOAT, 12};
            case VertexElementFormat::Float4: return {DXGI_FORMAT_R32G32B32A32_FLOAT, 16};
            case VertexElementFormat::Uint: return {DXGI_FORMAT_R32_UINT, 4};
            }
            throw std::invalid_argument("Unsupported programmable vertex format");
        }

        void WriteSampler(ID3D12Device& device, const SamplerDesc& desc, D3D12_CPU_DESCRIPTOR_HANDLE destination)
        {
            const auto address = [](SamplerAddressMode mode)
            {
                return mode == SamplerAddressMode::Clamp ? D3D12_TEXTURE_ADDRESS_MODE_CLAMP : D3D12_TEXTURE_ADDRESS_MODE_WRAP;
            };
            D3D12_SAMPLER_DESC native{};
            native.Filter = desc.m_Filter == SamplerFilter::Point ? D3D12_FILTER_MIN_MAG_MIP_POINT : D3D12_FILTER_MIN_MAG_MIP_LINEAR;
            native.AddressU = address(desc.m_AddressU);
            native.AddressV = address(desc.m_AddressV);
            native.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
            native.MaxAnisotropy = 1;
            native.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
            native.MaxLOD = D3D12_FLOAT32_MAX;
            device.CreateSampler(&native, destination);
        }

        void WriteBufferView(ID3D12Device& device, const ShaderBinding& binding, bool writable,
            D3D12_CPU_DESCRIPTOR_HANDLE destination)
        {
            auto& buffer = static_cast<D3D12Buffer&>(*binding.m_Buffer);
            const bool raw = !binding.m_StructureStride;
            const auto stride = raw ? 4u : binding.m_StructureStride;
            const auto count = static_cast<UINT>(GetBufferRangeSize(binding.m_BufferRange, buffer.GetDesc().m_SizeInBytes) / stride);
            if (writable)
            {
                D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
                view.Format = raw ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_UNKNOWN;
                view.ViewDimension = D3D12_UAV_DIMENSION_BUFFER;
                view.Buffer.FirstElement = binding.m_BufferRange.m_Offset / stride;
                view.Buffer.NumElements = count;
                view.Buffer.StructureByteStride = binding.m_StructureStride;
                view.Buffer.Flags = raw ? D3D12_BUFFER_UAV_FLAG_RAW : D3D12_BUFFER_UAV_FLAG_NONE;
                device.CreateUnorderedAccessView(buffer.GetNativeResource(), nullptr, &view, destination);
            }
            else
            {
                D3D12_SHADER_RESOURCE_VIEW_DESC view{};
                view.Format = raw ? DXGI_FORMAT_R32_TYPELESS : DXGI_FORMAT_UNKNOWN;
                view.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
                view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                view.Buffer.FirstElement = binding.m_BufferRange.m_Offset / stride;
                view.Buffer.NumElements = count;
                view.Buffer.StructureByteStride = binding.m_StructureStride;
                view.Buffer.Flags = raw ? D3D12_BUFFER_SRV_FLAG_RAW : D3D12_BUFFER_SRV_FLAG_NONE;
                device.CreateShaderResourceView(buffer.GetNativeResource(), &view, destination);
            }
        }

        void WriteTextureView(ID3D12Device& device, const ShaderBinding& binding, bool writable,
            D3D12_CPU_DESCRIPTOR_HANDLE destination)
        {
            auto& texture = static_cast<D3D12Texture&>(*binding.m_Texture);
            if (writable)
            {
                D3D12_UNORDERED_ACCESS_VIEW_DESC view{};
                view.Format = texture.GetFormat();
                view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
                view.Texture2D.MipSlice = binding.m_TextureRange.m_FirstMip;
                device.CreateUnorderedAccessView(texture.GetResource(), nullptr, &view, destination);
            }
            else
            {
                D3D12_SHADER_RESOURCE_VIEW_DESC view{};
                view.Format = texture.GetFormat();
                if (view.Format == DXGI_FORMAT_D32_FLOAT) view.Format = DXGI_FORMAT_R32_FLOAT;
                if (view.Format == DXGI_FORMAT_D24_UNORM_S8_UINT) view.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
                view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
                view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
                view.Texture2D.MostDetailedMip = binding.m_TextureRange.m_FirstMip;
                view.Texture2D.MipLevels = GetMipRangeCount(binding.m_TextureRange, texture.GetDesc().m_MipLevels);
                device.CreateShaderResourceView(texture.GetResource(), &view, destination);
            }
        }
    }

    D3D12ProgrammablePipeline::D3D12ProgrammablePipeline(ID3D12Device& device, const ComputePipelineDesc& desc,
        D3D12PipelineLibrary* library)
        : m_Device(&device), m_Name(desc.m_DebugName), m_Bindings(ReflectShader(desc.m_Shader, ShaderStage::Compute)),
          m_bCompute(true)
    {
        CreateRootSignature();
        D3D12_COMPUTE_PIPELINE_STATE_DESC native{};
        native.pRootSignature = m_Root.Get();
        native.CS = NativeBytecode(desc.m_Shader);
        CheckProgram(device, CreateComputePipelineTimed(device, native, m_Pipeline, m_Name, {.m_Library=library}), m_Name);
        SetD3D12DebugName(*m_Pipeline.Get(), m_Name);
    }

    D3D12ProgrammablePipeline::D3D12ProgrammablePipeline(ID3D12Device& device, const GraphicsPipelineDesc& desc,
        D3D12PipelineLibrary* library)
        : m_Device(&device), m_Name(desc.m_DebugName), m_ColorFormat(ToDxgiFormat(desc.m_ColorFormat)),
          m_DepthFormat(ToDxgiFormat(desc.m_DepthFormat)), m_bCompute(false)
    {
        ValidatePipelineDescription(desc);
        m_Bindings = ReflectShader(desc.m_VertexShader, ShaderStage::Vertex);
        if (!desc.m_PixelShader.m_Bytes.empty())
        {
            auto pixel = ReflectShader(desc.m_PixelShader, ShaderStage::Pixel);
            m_Bindings.insert(m_Bindings.end(), std::make_move_iterator(pixel.begin()), std::make_move_iterator(pixel.end()));
        }
        CreateRootSignature();
        std::vector<D3D12_INPUT_ELEMENT_DESC> input;
        for (const auto& element : desc.m_VertexElements)
        {
            const auto [format, size] = GetVertexFormat(element.m_Format);
            m_MinimumVertexStride = std::max(m_MinimumVertexStride, element.m_ByteOffset + size);
            input.push_back({element.m_Semantic.c_str(), element.m_SemanticIndex, format, 0, element.m_ByteOffset,
                             D3D12_INPUT_CLASSIFICATION_PER_VERTEX_DATA, 0});
        }
        D3D12_GRAPHICS_PIPELINE_STATE_DESC native{};
        native.pRootSignature = m_Root.Get();
        native.VS = NativeBytecode(desc.m_VertexShader);
        native.PS = NativeBytecode(desc.m_PixelShader);
        native.SampleMask = UINT_MAX;
        native.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        native.RasterizerState.CullMode = desc.m_CullMode == CullMode::Back ? D3D12_CULL_MODE_BACK :
            desc.m_CullMode == CullMode::Front ? D3D12_CULL_MODE_FRONT : D3D12_CULL_MODE_NONE;
        native.RasterizerState.DepthClipEnable = TRUE;
        native.DepthStencilState.DepthEnable = m_DepthFormat != DXGI_FORMAT_UNKNOWN;
        native.DepthStencilState.DepthWriteMask = desc.m_bDepthWrite ? D3D12_DEPTH_WRITE_MASK_ALL : D3D12_DEPTH_WRITE_MASK_ZERO;
        native.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        native.DepthStencilState.StencilReadMask = D3D12_DEFAULT_STENCIL_READ_MASK;
        native.DepthStencilState.StencilWriteMask = D3D12_DEFAULT_STENCIL_WRITE_MASK;
        native.DepthStencilState.FrontFace = {D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP,
            D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS};
        native.DepthStencilState.BackFace = native.DepthStencilState.FrontFace;
        for (auto& target : native.BlendState.RenderTarget)
            target = {FALSE, FALSE, D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD,
                D3D12_BLEND_ONE, D3D12_BLEND_ZERO, D3D12_BLEND_OP_ADD, D3D12_LOGIC_OP_NOOP, D3D12_COLOR_WRITE_ENABLE_ALL};
        if (desc.m_bPremultipliedAlpha)
        {
            auto& color=native.BlendState.RenderTarget[0];
            color.BlendEnable=TRUE;
            color.DestBlend=D3D12_BLEND_INV_SRC_ALPHA;
            color.DestBlendAlpha=D3D12_BLEND_INV_SRC_ALPHA;
        }
        native.InputLayout = {input.data(), static_cast<UINT>(input.size())};
        native.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        native.NumRenderTargets = m_ColorFormat == DXGI_FORMAT_UNKNOWN ? 0 : 1;
        native.RTVFormats[0] = m_ColorFormat;
        native.DSVFormat = m_DepthFormat;
        native.SampleDesc.Count = 1;
        CheckProgram(device, CreateGraphicsPipelineTimed(device, native, m_Pipeline, m_Name, {.m_Library=library}), m_Name);
        SetD3D12DebugName(*m_Pipeline.Get(), m_Name);
        CreateDrawSignatures();
    }

    void D3D12ProgrammablePipeline::CreateRootSignature()
    {
        if (m_Bindings.size() > 64)
            throw std::invalid_argument("Programmable root signature exceeds 64 resource bindings");
        std::vector<D3D12_DESCRIPTOR_RANGE> ranges(m_Bindings.size());
        std::vector<D3D12_ROOT_PARAMETER> parameters(m_Bindings.size());
        for (std::size_t i = 0; i < m_Bindings.size(); ++i)
        {
            const auto& binding = m_Bindings[i];
            ranges[i] = {GetRangeType(binding.m_Kind), 1, binding.m_Register, binding.m_Space, 0};
            parameters[i].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
            parameters[i].DescriptorTable = {1, &ranges[i]};
            parameters[i].ShaderVisibility = GetVisibility(binding.m_Stage);
        }
        D3D12_ROOT_SIGNATURE_DESC desc{};
        desc.NumParameters = static_cast<UINT>(parameters.size());
        desc.pParameters = parameters.data();
        desc.Flags = m_bCompute ? D3D12_ROOT_SIGNATURE_FLAG_NONE : D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;
        ComPtr<ID3DBlob> bytes;
        ComPtr<ID3DBlob> diagnostics;
        const auto result = D3D12SerializeRootSignature(&desc, D3D_ROOT_SIGNATURE_VERSION_1, &bytes, &diagnostics);
        if (FAILED(result) && diagnostics)
            throw std::runtime_error("Invalid programmable root signature for " + m_Name + ": " +
                static_cast<const char*>(diagnostics->GetBufferPointer()));
        ThrowIfFailed(result, "Serialize programmable root signature");
        ThrowIfFailed(m_Device->CreateRootSignature(0, bytes->GetBufferPointer(), bytes->GetBufferSize(), IID_PPV_ARGS(&m_Root)),
            "Create programmable root signature");
        IdentifyPipelineRoot(*m_Root.Get(), *bytes.Get());
    }

    void D3D12ProgrammablePipeline::CreateDrawSignatures()
    {
        D3D12_INDIRECT_ARGUMENT_DESC argument{};
        D3D12_COMMAND_SIGNATURE_DESC desc{};
        desc.NumArgumentDescs = 1;
        desc.pArgumentDescs = &argument;
        argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW;
        desc.ByteStride = sizeof(D3D12_DRAW_ARGUMENTS);
        ThrowIfFailed(m_Device->CreateCommandSignature(&desc, nullptr, IID_PPV_ARGS(&m_Draw)), "Create indirect draw signature");
        argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
        desc.ByteStride = sizeof(D3D12_DRAW_INDEXED_ARGUMENTS);
        ThrowIfFailed(m_Device->CreateCommandSignature(&desc, nullptr, IID_PPV_ARGS(&m_DrawIndexed)), "Create indexed indirect draw signature");
    }

    ID3D12CommandSignature* D3D12ProgrammablePipeline::GetDrawSignature(bool indexed) const noexcept
    {
        return indexed ? m_DrawIndexed.Get() : m_Draw.Get();
    }

    void D3D12ProgrammablePipeline::Retain(std::vector<ComPtr<IUnknown>>& objects, bool indirect, bool indexed) const
    {
        objects.emplace_back(m_Root.Get());
        objects.emplace_back(m_Pipeline.Get());
        if (indirect)
            objects.emplace_back(GetDrawSignature(indexed));
    }

    void D3D12ProgrammablePipeline::Bind(ID3D12GraphicsCommandList& commands, std::span<const ShaderBinding> bindings,
        D3D12FrameDescriptors& resources, D3D12FrameDescriptors& samplers, D3D12TransientUniformAllocator& uniforms) const
    {
        const auto samplerCount = static_cast<UINT>(std::ranges::count(m_Bindings, ShaderResourceKind::Sampler,
            &ReflectedShaderBinding::m_Kind));
        const auto resourceCount = static_cast<UINT>(m_Bindings.size()) - samplerCount;
        const auto resourceSlots = resourceCount ? resources.Allocate(m_Device, resourceCount) : D3D12FrameDescriptorRange{};
        const auto samplerSlots = samplerCount ? samplers.Allocate(m_Device, samplerCount) : D3D12FrameDescriptorRange{};
        ID3D12DescriptorHeap* heaps[2]{};
        UINT heapCount = 0;
        if (resourceCount) heaps[heapCount++] = resourceSlots.m_Heap;
        if (samplerCount) heaps[heapCount++] = samplerSlots.m_Heap;
        if (heapCount) commands.SetDescriptorHeaps(heapCount, heaps);
        commands.SetPipelineState(m_Pipeline.Get());
        if (m_bCompute) commands.SetComputeRootSignature(m_Root.Get());
        else commands.SetGraphicsRootSignature(m_Root.Get());

        UINT resourceSlot = 0;
        UINT samplerSlot = 0;
        for (UINT root = 0; root < m_Bindings.size(); ++root)
        {
            const auto& reflected = m_Bindings[root];
            const auto& binding = FindShaderBinding(bindings, reflected.m_Name);
            const bool writable = GetBindingAccess(reflected.m_Kind) == ResourceAccess::UnorderedAccess;
            const bool sampler = reflected.m_Kind == ShaderResourceKind::Sampler;
            const auto& range = sampler ? samplerSlots : resourceSlots;
            const auto slot = sampler ? samplerSlot++ : resourceSlot++;
            const auto cpu = range.CpuAt(slot);
            if (binding.m_Constants.size() == reflected.m_ConstantBytes && !binding.m_Constants.empty())
            {
                const auto size = static_cast<UINT>(AlignConstantBufferSize(reflected.m_ConstantBytes));
                const D3D12_CONSTANT_BUFFER_VIEW_DESC view{uniforms.Upload(m_Device, binding.m_Constants.data(),
                    binding.m_Constants.size()), size};
                m_Device->CreateConstantBufferView(&view, cpu);
            }
            else if (!binding.m_Constants.empty())
            {
                std::vector<std::byte> padded(reflected.m_ConstantBytes);
                std::ranges::copy(binding.m_Constants, padded.begin());
                const D3D12_CONSTANT_BUFFER_VIEW_DESC view{uniforms.Upload(m_Device, padded.data(), padded.size()),
                    static_cast<UINT>(AlignConstantBufferSize(padded.size()))};
                m_Device->CreateConstantBufferView(&view, cpu);
            }
            else if (binding.m_Sampler) WriteSampler(*m_Device, binding.m_Sampler->GetDesc(), cpu);
            else if (binding.m_Buffer) WriteBufferView(*m_Device, binding, writable, cpu);
            else WriteTextureView(*m_Device, binding, writable, cpu);
            if (m_bCompute) commands.SetComputeRootDescriptorTable(root, range.GpuAt(slot));
            else commands.SetGraphicsRootDescriptorTable(root, range.GpuAt(slot));
        }
    }
}
