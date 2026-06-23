#pragma once

#include "RHIFrame.h"
#include "RHIResource.h"

#include <cstdint>

namespace Ant::Render
{
    struct RenderMesh
    {
        // Borrowed RHI buffers; ownership stays with the renderer/resource layer.
        Ant::RHI::IRHIBuffer* m_VertexBuffer = nullptr;
        Ant::RHI::IRHIBuffer* m_IndexBuffer = nullptr;
        std::uint32_t m_VertexStrideInBytes = 0;
        std::uint32_t m_VertexCount = 0;
        Ant::RHI::IndexFormat m_IndexFormat = Ant::RHI::IndexFormat::Uint32;
        std::uint32_t m_IndexCount = 0;
        std::uint32_t m_StartIndex = 0;
        std::int32_t m_BaseVertex = 0;

        bool IsValid() const noexcept
        {
            return m_VertexBuffer != nullptr
                && m_IndexBuffer != nullptr
                && m_VertexStrideInBytes > 0
                && m_VertexCount > 0
                && m_IndexCount > 0
                && (m_IndexCount % 3) == 0
                && m_VertexBuffer->GetDesc().m_Usage == Ant::RHI::BufferUsage::Vertex
                && m_IndexBuffer->GetDesc().m_Usage == Ant::RHI::BufferUsage::Index
                && m_VertexBuffer->GetDesc().m_SizeInBytes >=
                    (static_cast<std::uint64_t>(m_VertexStrideInBytes) * m_VertexCount)
                && m_IndexBuffer->GetDesc().m_SizeInBytes >=
                    (static_cast<std::uint64_t>(sizeof(std::uint32_t)) * m_IndexCount);
        }

        Ant::RHI::DrawMeshDesc ToDrawMeshDesc() const noexcept
        {
            return Ant::RHI::DrawMeshDesc{
                .m_VertexBuffer = m_VertexBuffer,
                .m_IndexBuffer = m_IndexBuffer,
                .m_VertexStrideInBytes = m_VertexStrideInBytes,
                .m_VertexCount = m_VertexCount,
                .m_IndexFormat = m_IndexFormat,
                .m_IndexCount = m_IndexCount,
                .m_StartIndex = m_StartIndex,
                .m_BaseVertex = m_BaseVertex,
            };
        }
    };
}
