#include "StaticMeshRenderResource.h"

#include "StaticMeshAsset.h"
#include "MeshShaderLayout.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

namespace Ant::Render
{
    namespace
    {
        PackedStaticMeshVertex PackSurface(const Ant::Asset::StaticMeshVertex& vertex) noexcept
        {
            return {
                .m_Position = {static_cast<float>(vertex.m_Position.X()), static_cast<float>(vertex.m_Position.Y()),
                    static_cast<float>(vertex.m_Position.Z())},
                .m_UV = {static_cast<float>(vertex.m_UV.X()), static_cast<float>(vertex.m_UV.Y())},
                .m_Normal = {static_cast<float>(vertex.m_Normal.X()), static_cast<float>(vertex.m_Normal.Y()),
                    static_cast<float>(vertex.m_Normal.Z())},
                .m_Tangent = {static_cast<float>(vertex.m_Tangent.X()), static_cast<float>(vertex.m_Tangent.Y()),
                    static_cast<float>(vertex.m_Tangent.Z()), static_cast<float>(vertex.m_Tangent.W())},
            };
        }

        std::uint32_t VertexStride(const Ant::Asset::StaticMeshAsset& asset) noexcept
        {
            return static_cast<std::uint32_t>(asset.GetSkinVertices().empty() ? sizeof(PackedStaticMeshVertex)
                                                                                : sizeof(PackedSkinnedMeshVertex));
        }

        bool CanUpload(const Ant::Asset::StaticMeshAsset& asset) noexcept
        {
            const auto maxDrawCount = std::numeric_limits<std::uint32_t>::max();
            return asset.CanPackRenderVertices() && asset.GetVertexCount() <= maxDrawCount &&
                asset.GetIndexCount() != 0 && asset.GetIndexCount() <= maxDrawCount;
        }

        template<typename Upload>
        auto PackVertexRange(const Ant::Asset::StaticMeshAsset& asset, std::size_t first,
                             std::size_t count, Upload&& upload)
        {
            const auto vertices = std::span(asset.GetVertices()).subspan(first, count);
            const auto& skin = asset.GetSkinVertices();
            if (skin.empty())
            {
                std::vector<PackedStaticMeshVertex> packed;
                packed.reserve(count);
                for (const auto& vertex : vertices)
                    packed.push_back(PackSurface(vertex));
                return upload(std::as_bytes(std::span(packed)));
            }
            std::vector<PackedSkinnedMeshVertex> packed;
            packed.reserve(count);
            for (std::size_t i = 0; i < count; ++i)
            {
                const auto& influences = skin[first + i];
                packed.push_back({PackSurface(vertices[i]),
                    {influences.m_Joints[0], influences.m_Joints[1], influences.m_Joints[2], influences.m_Joints[3]},
                    {influences.m_Weights[0], influences.m_Weights[1], influences.m_Weights[2], influences.m_Weights[3]}});
            }
            return upload(std::as_bytes(std::span(packed)));
        }

        RenderMesh DescribeMesh(const Ant::Asset::StaticMeshAsset& asset,
                                Ant::RHI::IRHIBuffer* vertices, Ant::RHI::IRHIBuffer* indices) noexcept
        {
            return {
                .m_VertexBuffer = vertices,
                .m_IndexBuffer = indices,
                .m_VertexStrideInBytes = VertexStride(asset),
                .m_VertexCount = static_cast<std::uint32_t>(asset.GetVertexCount()),
                .m_IndexFormat = Ant::RHI::IndexFormat::Uint32,
                .m_IndexCount = static_cast<std::uint32_t>(asset.GetIndexCount()),
            };
        }
    }

    bool StaticMeshRenderResource::Init(
        Ant::RHI::IRHIDevice& device,
        const Ant::Asset::StaticMeshAsset& asset,
        std::string debugName)
    {
        if (!CanUpload(asset))
            return false;

        auto vertexBuffer = PackVertexRange(asset, 0, asset.GetVertexCount(), [&device, &debugName](auto bytes) {
            const Ant::RHI::BufferInitialData data{bytes.data(), bytes.size()};
            return device.CreateBuffer({data.m_SizeInBytes, Ant::RHI::BufferUsage::Vertex, debugName + ".Vertices"}, &data);
        });

        const Ant::RHI::BufferInitialData indexInitialData{
            .m_Data = asset.GetIndices().data(),
            .m_SizeInBytes = sizeof(std::uint32_t) * static_cast<std::uint64_t>(asset.GetIndexCount()),
        };
        Ant::UniquePtr<Ant::RHI::IRHIBuffer> indexBuffer = device.CreateBuffer(
            Ant::RHI::BufferDesc{
                .m_SizeInBytes = indexInitialData.m_SizeInBytes,
                .m_Usage = Ant::RHI::BufferUsage::Index,
                .m_DebugName = debugName + ".Indices",
            },
            &indexInitialData);

        const auto renderMesh = DescribeMesh(asset, vertexBuffer.get(), indexBuffer.get());

        if (!renderMesh.IsValid())
        {
            return false;
        }

        SetDebugName(debugName);

        Reset();
        m_StagedVertexBuffer = std::move(vertexBuffer);
        m_StagedIndexBuffer = std::move(indexBuffer);
        m_StagedRenderMesh = renderMesh;
        m_StagedLocalBounds = asset.GetLocalBounds();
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

    std::uint64_t StaticMeshRenderResource::GetPendingUploadBytes(const Ant::Asset::StaticMeshAsset& asset) const noexcept
    {
        const auto total = static_cast<std::uint64_t>(VertexStride(asset)) * asset.GetVertexCount() +
            sizeof(std::uint32_t) * static_cast<std::uint64_t>(asset.GetIndexCount());
        return IsValid() ? 0 : total - m_UploadedBytes;
    }

    std::uint64_t StaticMeshRenderResource::UploadNext(Ant::RHI::IRHIDevice& device,
        const Ant::Asset::StaticMeshAsset& asset, std::uint64_t maxBytes, bool wait)
    {
        using namespace Ant::RHI;
        if (IsValid())
            return 0;
        if (!CanUpload(asset))
            throw std::invalid_argument("Cannot pack streamed mesh " + std::string(GetDebugName()));

        const auto vertexStride = VertexStride(asset);
        const auto vertexBytes = static_cast<std::uint64_t>(vertexStride) * asset.GetVertexCount();
        const auto indexBytes = sizeof(std::uint32_t) * static_cast<std::uint64_t>(asset.GetIndexCount());
        const bool vertices = m_UploadedBytes < vertexBytes;
        const auto stride = vertices ? vertexStride : sizeof(std::uint32_t);
        const auto bufferBytes = vertices ? vertexBytes : indexBytes;
        const auto offset = vertices ? m_UploadedBytes : m_UploadedBytes - vertexBytes;
        const auto count = static_cast<std::size_t>(std::min(maxBytes, bufferBytes - offset) / stride);
        if (!count)
            return 0;

        auto& buffer = vertices ? m_StagedVertexBuffer : m_StagedIndexBuffer;
        if (!buffer)
        {
            buffer = device.CreateBuffer({bufferBytes, vertices ? BufferUsage::Vertex : BufferUsage::Index,
                std::string(GetDebugName()) + (vertices ? ".Vertices" : ".Indices")});
            if (!buffer)
                throw std::runtime_error("Could not allocate buffers for streamed mesh " + std::string(GetDebugName()));
        }
        const auto upload = [&](std::span<const std::byte> bytes) {
            return device.UploadStreamedBufferRange(*buffer, offset, bytes, wait);
        };
        const auto first = static_cast<std::size_t>(offset / stride);
        const auto accepted = vertices ? PackVertexRange(asset, first, count, upload)
            : upload(std::as_bytes(std::span(asset.GetIndices()).subspan(first, count)));
        if (!accepted)
            return 0;

        const auto bytes = count * stride;
        m_UploadedBytes += bytes;
        if (m_UploadedBytes == vertexBytes + indexBytes)
        {
            m_StagedRenderMesh = DescribeMesh(asset, m_StagedVertexBuffer.get(), m_StagedIndexBuffer.get());
            m_StagedLocalBounds = asset.GetLocalBounds();
            if (!InitResource(device))
                throw std::runtime_error("Could not publish streamed mesh " + std::string(GetDebugName()));
        }
        return bytes;
    }

    std::uint32_t StaticMeshRenderResource::PrepareShadowRanges(
        const Ant::Asset::StaticMeshAsset& asset, std::uint32_t triangleBudget)
    {
        if (m_bShadowRangesReady || !IsValid()) return 0;
        const auto& skin = asset.GetSkinVertices();
        const auto& indices = asset.GetIndices();
        const auto& vertices = asset.GetVertices();
        const auto& sections = asset.GetSections();
        const std::uint32_t batch = (skin.empty() ? 256u : 2048u) * 3;
        if (indices.size() != m_RenderMesh.m_IndexCount || vertices.size() != m_RenderMesh.m_VertexCount ||
            (indices.size() <= batch && sections.size() <= 1)) return 0;
        // The asset has already passed StaticMeshAsset validation: sections
        // form an ordered contiguous cover. Never split a batch on a budget
        // boundary, so different camera paths produce identical draw ranges.
        std::uint32_t spent = 0;
        while (m_ShadowNextIndex < m_RenderMesh.m_IndexCount)
        {
            const auto end = sections.empty() ? m_RenderMesh.m_IndexCount :
                sections[m_ShadowSection].m_FirstIndex + sections[m_ShadowSection].m_IndexCount;
            const auto count = std::min(batch, end - m_ShadowNextIndex);
            if (count / 3 > triangleBudget - spent) return spent;
            const auto& first = vertices[indices[m_ShadowNextIndex]].m_Position;
            Ant::Math::Box bounds(first, first);
            for (auto j = m_ShadowNextIndex + 1; j < m_ShadowNextIndex + count; ++j)
                bounds.Include(vertices[indices[j]].m_Position);
            if (!skin.empty())
            {
                static_assert(Ant::RHI::MaxSkinJoints <= 64);
                std::uint64_t mask = 0;
                for (auto j = m_ShadowNextIndex; j < m_ShadowNextIndex + count; ++j)
                {
                    const auto& v = skin[indices[j]];
                    for (std::size_t i = 0; i < v.m_Weights.size(); ++i)
                        if (v.m_Weights[i] > 0) mask |= std::uint64_t{1} << v.m_Joints[i];
                }
                m_ShadowJoints.push_back(mask);
            }
            m_ShadowRanges.push_back({(bounds.Min() + bounds.Max()) * .5, (bounds.Max() - bounds.Min()) * .5,
                m_ShadowNextIndex, count, m_ShadowSection});
            m_ShadowNextIndex += count;
            spent += count / 3;
            if (m_ShadowNextIndex == end) ++m_ShadowSection;
        }
        m_bShadowRangesReady = true;
        return spent;
    }

    void StaticMeshRenderResource::PoseShadowRanges(const Ant::RHI::MeshSkinPalette& palette,
        std::vector<ShadowRange>& result) const
    {
        using Ant::Math::Vector3;
        result.clear();
        if (!m_bShadowRangesReady || m_ShadowJoints.size() != m_ShadowRanges.size()) return;
        result.reserve(m_ShadowRanges.size());
        for (std::size_t i = 0; i < m_ShadowRanges.size(); ++i)
        {
            auto range = m_ShadowRanges[i];
            const auto& c = range.m_Center;
            const auto& h = range.m_HalfSize;
            double lo[3], hi[3];
            std::fill_n(lo, 3, std::numeric_limits<double>::infinity());
            std::fill_n(hi, 3, -std::numeric_limits<double>::infinity());
            // Nonnegative weights put every vertex inside the convex hull
            // of its joint images. Use the same float matrices as SkinPosition.
            for (auto mask = m_ShadowJoints[i]; mask; mask &= mask - 1)
            {
                const auto& matrix = palette.m_Matrices[std::countr_zero(mask)];
                for (int axis = 0; axis < 3; ++axis)
                {
                    const double x = matrix[axis], y = matrix[axis+4], z = matrix[axis+8], t = matrix[axis+12];
                    const double center = x*c.X() + y*c.Y() + z*c.Z() + t;
                    const double half = std::abs(x)*h.X() + std::abs(y)*h.Y() + std::abs(z)*h.Z();
                    // Asset validation accepts a float weight sum within 1e-4
                    // of unity. Bound it separately from matrix cancellation.
                    const double magnitude = std::abs(x*c.X()) + std::abs(y*c.Y()) + std::abs(z*c.Z()) + std::abs(t) + half;
                    const double pad = .000101 * (std::abs(center)+half) +
                        magnitude * (64 * std::numeric_limits<float>::epsilon());
                    if (!(magnitude < std::numeric_limits<float>::max()))
                    {
                        result.clear();
                        return;
                    }
                    lo[axis] = std::min(lo[axis], center - half - pad);
                    hi[axis] = std::max(hi[axis], center + half + pad);
                }
            }
            const Vector3 minimum(lo[0], lo[1], lo[2]), maximum(hi[0], hi[1], hi[2]);
            range.m_Center = (minimum + maximum) * .5;
            range.m_HalfSize = (maximum - minimum) * .5;
            result.push_back(range);
        }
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
        m_ShadowRanges.clear();
        m_ShadowJoints.clear();
        m_ShadowSection = m_ShadowNextIndex = 0;
        m_bShadowRangesReady = false;
        m_LocalBounds = Ant::Math::Bounds();
        m_IndexBuffer.reset();
        m_VertexBuffer.reset();
        m_StagedRenderMesh = {};
        m_StagedLocalBounds = Ant::Math::Bounds();
        m_StagedIndexBuffer.reset();
        m_StagedVertexBuffer.reset();
        m_UploadedBytes = 0;
    }
}
