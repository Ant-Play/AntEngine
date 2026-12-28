#pragma once

#include "RenderResource.h"
#include "RenderMesh.h"
#include "RHIDevice.h"
#include "RHIResource.h"

#include "Math/Bounds.h"
#include "Templates/UniquePtr.h"

#include <span>
#include <string>
#include <vector>

namespace Ant::Asset
{
    class StaticMeshAsset;
}

namespace Ant::Render
{
    class StaticMeshRenderResource final : public RenderResource
    {
    public:
        StaticMeshRenderResource() = default;
        ~StaticMeshRenderResource() override = default;

        StaticMeshRenderResource(const StaticMeshRenderResource&) = delete;
        StaticMeshRenderResource& operator=(const StaticMeshRenderResource&) = delete;
        StaticMeshRenderResource(StaticMeshRenderResource&&) = delete;
        StaticMeshRenderResource& operator=(StaticMeshRenderResource&&) = delete;

        bool Init(
            Ant::RHI::IRHIDevice& device,
            const Ant::Asset::StaticMeshAsset& asset,
            std::string debugName);
        // Uploads one contiguous range. Until both buffers are complete, IsValid() remains false.
        [[nodiscard]] std::uint64_t UploadNext(Ant::RHI::IRHIDevice& device,
            const Ant::Asset::StaticMeshAsset& asset, std::uint64_t maxBytes, bool wait);
        [[nodiscard]] std::uint64_t GetPendingUploadBytes(const Ant::Asset::StaticMeshAsset& asset) const noexcept;
        void Reset() noexcept;

        bool IsValid() const noexcept;
        const RenderMesh& GetRenderMesh() const noexcept;
        const Ant::Math::Bounds& GetLocalBounds() const noexcept;

        // Bounds of consecutive resident triangles. Ranges never straddle a
        // material boundary and instances share the same mesh-space bounds.
        struct ShadowRange
        {
            Ant::Math::Vector3 m_Center, m_HalfSize;
            std::uint32_t m_FirstIndex = 0, m_IndexCount = 0, m_Section = 0;
        };
        // The whole mesh must still cast until all sections have bounds.
        [[nodiscard]] std::span<const ShadowRange> GetShadowRanges() const noexcept
        {
            if (!m_bShadowRangesReady || !m_ShadowJoints.empty()) return {};
            return m_ShadowRanges;
        }

    private:
        friend class SceneDrawSubmission;
        std::uint32_t PrepareShadowRanges(const Ant::Asset::StaticMeshAsset& asset, std::uint32_t triangleBudget);
        std::uint32_t m_ShadowSection = 0, m_ShadowNextIndex = 0;
        bool m_bShadowRangesReady = false;
        std::vector<ShadowRange> m_ShadowRanges;
        // One nonzero influence mask per bind-space range for skinned meshes only.
        std::vector<std::uint64_t> m_ShadowJoints;
        void PoseShadowRanges(const Ant::RHI::MeshSkinPalette&, std::vector<ShadowRange>& result) const;

        bool InitRHI(Ant::RHI::IRHIDevice& device) override;
        void ReleaseRHI() noexcept override;

        Ant::UniquePtr<Ant::RHI::IRHIBuffer> m_VertexBuffer;
        Ant::UniquePtr<Ant::RHI::IRHIBuffer> m_IndexBuffer;
        Ant::UniquePtr<Ant::RHI::IRHIBuffer> m_StagedVertexBuffer;
        Ant::UniquePtr<Ant::RHI::IRHIBuffer> m_StagedIndexBuffer;
        RenderMesh m_RenderMesh;
        RenderMesh m_StagedRenderMesh;
        Ant::Math::Bounds m_LocalBounds;
        Ant::Math::Bounds m_StagedLocalBounds;
        std::uint64_t m_UploadedBytes = 0;
    };
}
