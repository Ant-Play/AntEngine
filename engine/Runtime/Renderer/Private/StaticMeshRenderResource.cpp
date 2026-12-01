#include "StaticMeshRenderResource.h"

#include "StaticMeshAsset.h"
#include "MeshShaderLayout.h"

#include "Math/Bounds.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace Ant::Render
{
    namespace
    {
        bool BuildPackedVertices(
            const Ant::Asset::StaticMeshAsset& asset,
            std::vector<PackedStaticMeshVertex>& outVertices)
        {
            outVertices.clear();
            outVertices.reserve(asset.GetVertexCount());

            for (const Ant::Asset::StaticMeshVertex& sourceVertex : asset.GetVertices())
            {
                const float x = static_cast<float>(sourceVertex.m_Position.X());
                const float y = static_cast<float>(sourceVertex.m_Position.Y());
                const float z = static_cast<float>(sourceVertex.m_Position.Z());
                const float u = static_cast<float>(sourceVertex.m_UV.X());
                const float v = static_cast<float>(sourceVertex.m_UV.Y());
                const float nx = static_cast<float>(sourceVertex.m_Normal.X());
                const float ny = static_cast<float>(sourceVertex.m_Normal.Y());
                const float nz = static_cast<float>(sourceVertex.m_Normal.Z());
                const float tx = static_cast<float>(sourceVertex.m_Tangent.X());
                const float ty = static_cast<float>(sourceVertex.m_Tangent.Y());
                const float tz = static_cast<float>(sourceVertex.m_Tangent.Z());
                if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z) ||
                    !std::isfinite(u) || !std::isfinite(v) ||
                    !std::isfinite(nx) || !std::isfinite(ny) || !std::isfinite(nz) ||
                    !std::isfinite(tx) || !std::isfinite(ty) || !std::isfinite(tz))
                {
                    return false;
                }

                outVertices.push_back(PackedStaticMeshVertex{
                    .m_Position = { x, y, z },
                    .m_UV = { u, v },
                    .m_Normal = { nx, ny, nz },
                    .m_Tangent = {tx, ty, tz, static_cast<float>(sourceVertex.m_Tangent.W())},
                });
            }

            return true;
        }

        Ant::Math::Bounds ComputeLocalBounds(const Ant::Asset::StaticMeshAsset& asset) noexcept
        {
            const std::vector<Ant::Asset::StaticMeshVertex>& vertices = asset.GetVertices();
            if (vertices.empty())
            {
                return Ant::Math::Bounds();
            }

            Ant::Math::Box box(vertices.front().m_Position, vertices.front().m_Position);
            for (const Ant::Asset::StaticMeshVertex& vertex : vertices)
            {
                box.Include(vertex.m_Position);
            }
            return Ant::Math::Bounds::FromBox(box);
        }

        bool CanRepresentAsBufferSize(std::size_t count, std::size_t stride) noexcept
        {
            return count <= (std::numeric_limits<std::uint64_t>::max() / stride);
        }

        bool CanRepresentAsDrawCount(std::size_t count) noexcept
        {
            return count <= static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max());
        }
    }

    bool StaticMeshRenderResource::Init(
        Ant::RHI::IRHIDevice& device,
        const Ant::Asset::StaticMeshAsset& asset,
        std::string debugName)
    {
        const Ant::Asset::MeshValidationResult validation = asset.Validate();
        if (!validation.IsValid())
        {
            return false;
        }

        std::vector<PackedStaticMeshVertex> vertices;
        if (!BuildPackedVertices(asset, vertices))
        {
            return false;
        }

        const std::size_t indexCount = asset.GetIndices().size();
        if (!CanRepresentAsDrawCount(vertices.size()) ||
            !CanRepresentAsDrawCount(indexCount) ||
            !CanRepresentAsBufferSize(vertices.size(), sizeof(PackedStaticMeshVertex)) ||
            !CanRepresentAsBufferSize(indexCount, sizeof(std::uint32_t)))
        {
            return false;
        }

        const Ant::Math::Bounds localBounds = ComputeLocalBounds(asset);
        const auto& skin = asset.GetSkinVertices();
        std::vector<PackedSkinnedMeshVertex> skinnedVertices;
        std::uint32_t stride = sizeof(PackedStaticMeshVertex);
        const void* vertexData = vertices.data();
        if (!skin.empty())
        {
            skinnedVertices.resize(vertices.size());
            for (std::size_t i = 0; i < vertices.size(); ++i)
            {
                auto& vertex = skinnedVertices[i];
                vertex.m_Surface = vertices[i];
                std::copy(skin[i].m_Joints.begin(), skin[i].m_Joints.end(), vertex.m_Joints);
                std::copy(skin[i].m_Weights.begin(), skin[i].m_Weights.end(), vertex.m_Weights);
            }
            stride = sizeof(PackedSkinnedMeshVertex);
            vertexData = skinnedVertices.data();
        }
        const Ant::RHI::BufferInitialData vertexInitialData{
            .m_Data = vertexData,
            .m_SizeInBytes = static_cast<std::uint64_t>(stride) * vertices.size(),
        };
        Ant::UniquePtr<Ant::RHI::IRHIBuffer> vertexBuffer = device.CreateBuffer(
            Ant::RHI::BufferDesc{
                .m_SizeInBytes = vertexInitialData.m_SizeInBytes,
                .m_Usage = Ant::RHI::BufferUsage::Vertex,
                .m_DebugName = debugName + ".Vertices",
            },
            &vertexInitialData);

        const Ant::RHI::BufferInitialData indexInitialData{
            .m_Data = asset.GetIndices().data(),
            .m_SizeInBytes = sizeof(std::uint32_t) * indexCount,
        };
        Ant::UniquePtr<Ant::RHI::IRHIBuffer> indexBuffer = device.CreateBuffer(
            Ant::RHI::BufferDesc{
                .m_SizeInBytes = indexInitialData.m_SizeInBytes,
                .m_Usage = Ant::RHI::BufferUsage::Index,
                .m_DebugName = debugName + ".Indices",
            },
            &indexInitialData);

        RenderMesh renderMesh{
            .m_VertexBuffer = vertexBuffer.get(),
            .m_IndexBuffer = indexBuffer.get(),
            .m_VertexStrideInBytes = stride,
            .m_VertexCount = static_cast<std::uint32_t>(vertices.size()),
            .m_IndexFormat = Ant::RHI::IndexFormat::Uint32,
            .m_IndexCount = static_cast<std::uint32_t>(indexCount),
        };

        if (!renderMesh.IsValid())
        {
            return false;
        }

        SetDebugName(debugName);

        ReleaseResource();
        m_StagedVertexBuffer = std::move(vertexBuffer);
        m_StagedIndexBuffer = std::move(indexBuffer);
        m_StagedRenderMesh = RenderMesh{
            .m_VertexBuffer = m_StagedVertexBuffer.get(),
            .m_IndexBuffer = m_StagedIndexBuffer.get(),
            .m_VertexStrideInBytes = renderMesh.m_VertexStrideInBytes,
            .m_VertexCount = renderMesh.m_VertexCount,
            .m_IndexFormat = renderMesh.m_IndexFormat,
            .m_IndexCount = renderMesh.m_IndexCount,
            .m_StartIndex = renderMesh.m_StartIndex,
            .m_BaseVertex = renderMesh.m_BaseVertex,
        };
        m_StagedLocalBounds = localBounds;
        if (!InitResource(device))
        {
            m_StagedRenderMesh = {};
            m_StagedLocalBounds = Ant::Math::Bounds();
            m_StagedIndexBuffer.reset();
            m_StagedVertexBuffer.reset();
            return false;
        }

        return true;
    }

    void StaticMeshRenderResource::Reset() noexcept
    {
        ReleaseResource();
        ReleaseRHI();
    }

    bool StaticMeshRenderResource::IsValid() const noexcept
    {
        return IsInitialized() && m_RenderMesh.IsValid();
    }

    const RenderMesh& StaticMeshRenderResource::GetRenderMesh() const noexcept
    {
        return m_RenderMesh;
    }

    const Ant::Math::Bounds& StaticMeshRenderResource::GetLocalBounds() const noexcept
    {
        return m_LocalBounds;
    }

    bool StaticMeshRenderResource::InitRHI(Ant::RHI::IRHIDevice&)
    {
        if (m_StagedVertexBuffer == nullptr ||
            m_StagedIndexBuffer == nullptr ||
            !m_StagedRenderMesh.IsValid())
        {
            return false;
        }

        m_VertexBuffer = std::move(m_StagedVertexBuffer);
        m_IndexBuffer = std::move(m_StagedIndexBuffer);
        m_RenderMesh = RenderMesh{
            .m_VertexBuffer = m_VertexBuffer.get(),
            .m_IndexBuffer = m_IndexBuffer.get(),
            .m_VertexStrideInBytes = m_StagedRenderMesh.m_VertexStrideInBytes,
            .m_VertexCount = m_StagedRenderMesh.m_VertexCount,
            .m_IndexFormat = m_StagedRenderMesh.m_IndexFormat,
            .m_IndexCount = m_StagedRenderMesh.m_IndexCount,
            .m_StartIndex = m_StagedRenderMesh.m_StartIndex,
            .m_BaseVertex = m_StagedRenderMesh.m_BaseVertex,
        };
        m_LocalBounds = m_StagedLocalBounds;
        m_StagedRenderMesh = {};
        m_StagedLocalBounds = Ant::Math::Bounds();
        return true;
    }

    void StaticMeshRenderResource::ReleaseRHI() noexcept
    {
        m_RenderMesh = {};
        m_LocalBounds = Ant::Math::Bounds();
        m_IndexBuffer.reset();
        m_VertexBuffer.reset();
        m_StagedRenderMesh = {};
        m_StagedLocalBounds = Ant::Math::Bounds();
        m_StagedIndexBuffer.reset();
        m_StagedVertexBuffer.reset();
    }
}
