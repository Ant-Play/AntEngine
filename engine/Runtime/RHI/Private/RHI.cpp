#include "RHI.h"

namespace Ant::RHI
{
    void IRHIGraphicsEncoder::SetGraphicsPipeline(GraphicsPipeline pipeline)
    {
        if (pipeline != GraphicsPipeline::Surface && pipeline != GraphicsPipeline::DepthOnly)
        {
            throw std::invalid_argument("Graphics encoder received an unsupported pipeline");
        }
        ValidateGraphicsPipeline(pipeline);
        m_BoundGraphicsPipeline = pipeline;
        m_bHasGraphicsPipeline = true;
    }

    void IRHIGraphicsEncoder::BindVertexBuffer(
        IRHIBuffer& buffer, std::uint32_t strideInBytes, std::uint32_t vertexCount)
    {
        ValidateGraphicsInput(buffer);
        if (buffer.GetDesc().m_Usage != BufferUsage::Vertex || strideInBytes < 3 * sizeof(float) ||
            vertexCount == 0 || static_cast<std::uint64_t>(strideInBytes) * vertexCount > buffer.GetDesc().m_SizeInBytes)
        {
            throw std::invalid_argument("Graphics encoder vertex input does not fit its buffer or layout");
        }
        m_GraphicsInputs.m_VertexBuffer = &buffer;
        m_GraphicsInputs.m_VertexStrideInBytes = strideInBytes;
        m_GraphicsInputs.m_VertexCount = vertexCount;
    }

    void IRHIGraphicsEncoder::BindIndexBuffer(IRHIBuffer& buffer, IndexFormat format)
    {
        ValidateGraphicsInput(buffer);
        if (buffer.GetDesc().m_Usage != BufferUsage::Index || format != IndexFormat::Uint32 ||
            buffer.GetDesc().m_SizeInBytes < sizeof(std::uint32_t))
        {
            throw std::invalid_argument("Graphics encoder requires a uint32 index buffer");
        }
        m_GraphicsInputs.m_IndexBuffer = &buffer;
        m_GraphicsInputs.m_IndexFormat = format;
    }

    void IRHIGraphicsEncoder::DrawIndexed(
        std::uint32_t indexCount, std::uint32_t startIndex, std::int32_t baseVertex)
    {
        if (!m_bHasGraphicsPipeline || m_GraphicsInputs.m_VertexBuffer == nullptr ||
            m_GraphicsInputs.m_IndexBuffer == nullptr)
        {
            throw std::logic_error("DrawIndexed requires a pipeline, vertex buffer, and index buffer");
        }
        ValidateGraphicsPipeline(m_BoundGraphicsPipeline);
        const auto indexEnd = static_cast<std::uint64_t>(startIndex) + indexCount;
        if (indexCount == 0 || indexCount % 3 != 0 || baseVertex != 0 ||
            indexEnd * sizeof(std::uint32_t) > m_GraphicsInputs.m_IndexBuffer->GetDesc().m_SizeInBytes)
        {
            throw std::invalid_argument("DrawIndexed range is invalid for the indexed triangle input");
        }

        DrawMeshDesc draw = m_GraphicsInputs;
        draw.m_IndexCount = indexCount;
        draw.m_StartIndex = startIndex;
        draw.m_BaseVertex = baseVertex;
        DrawMesh(draw);
    }

    void IRHIGraphicsEncoder::ResetGraphicsBindings() noexcept
    {
        m_bHasGraphicsPipeline = false;
        m_GraphicsInputs = {};
    }

    void IRHICommandList::DispatchCompute(const ComputeDispatchDesc& desc)
    {
        if (!IsComputeDispatchValid(desc))
        {
            throw std::invalid_argument("Compute pipeline, storage binding, constants, or groups are invalid");
        }

        // Keep existing minimal backends that provide the fill operation working.
        FillBufferUint32(*desc.m_StorageBuffer, desc.m_Constants[0], desc.m_Constants[2], desc.m_Constants[1]);
    }
}
