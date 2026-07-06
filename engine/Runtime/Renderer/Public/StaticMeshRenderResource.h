#pragma once

#include "RenderResource.h"
#include "RenderMesh.h"
#include "RHIDevice.h"
#include "RHIResource.h"

#include "Math/Bounds.h"

#include <memory>
#include <string>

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
        void Reset() noexcept;

        bool IsValid() const noexcept;
        const RenderMesh& GetRenderMesh() const noexcept;
        const Ant::Math::Bounds& GetLocalBounds() const noexcept;

    private:
        bool InitRHI(Ant::RHI::IRHIDevice& device) override;
        void ReleaseRHI() noexcept override;

        std::unique_ptr<Ant::RHI::IRHIBuffer> m_VertexBuffer;
        std::unique_ptr<Ant::RHI::IRHIBuffer> m_IndexBuffer;
        std::unique_ptr<Ant::RHI::IRHIBuffer> m_StagedVertexBuffer;
        std::unique_ptr<Ant::RHI::IRHIBuffer> m_StagedIndexBuffer;
        RenderMesh m_RenderMesh;
        RenderMesh m_StagedRenderMesh;
        Ant::Math::Bounds m_LocalBounds;
        Ant::Math::Bounds m_StagedLocalBounds;
    };
}
