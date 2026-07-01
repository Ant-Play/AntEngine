#pragma once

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
    class StaticMeshRenderResource final
    {
    public:
        StaticMeshRenderResource() = default;
        ~StaticMeshRenderResource() = default;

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
        std::unique_ptr<Ant::RHI::IRHIBuffer> m_VertexBuffer;
        std::unique_ptr<Ant::RHI::IRHIBuffer> m_IndexBuffer;
        RenderMesh m_RenderMesh;
        Ant::Math::Bounds m_LocalBounds;
    };
}
