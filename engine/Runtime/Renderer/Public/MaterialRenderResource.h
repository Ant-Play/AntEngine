#pragma once

#include "RenderResource.h"

#include "Math/Color.h"
#include "RHIDevice.h"
#include "Templates/UniquePtr.h"

#include <cstdint>
#include <string>

namespace Ant::Asset
{
    class MaterialAsset;
    class TextureAsset;
}

namespace Ant::Render
{
    class MaterialRenderResource final : public RenderResource
    {
    public:
        bool Init(
            Ant::RHI::IRHIDevice& device,
            const Ant::Asset::MaterialAsset& material,
            std::uint64_t revision,
            std::string debugName);
        bool Init(
            Ant::RHI::IRHIDevice& device,
            const Ant::Asset::MaterialAsset& material,
            const Ant::Asset::TextureAsset* albedoTexture,
            std::uint64_t revision,
            std::string debugName);
        bool InitFallback(
            Ant::RHI::IRHIDevice& device,
            const Ant::Math::LinearColor& baseColor,
            std::uint64_t revision,
            std::string debugName);

        void Reset() noexcept;
        bool IsValid() const noexcept;
        const Ant::Math::LinearColor& GetBaseColor() const noexcept;
        const Ant::RHI::MaterialBinding& GetBinding() const noexcept;
        std::uint64_t GetRevision() const noexcept;
        bool HasAlbedoTexture() const noexcept;

    private:
        bool InitFromData(
            Ant::RHI::IRHIDevice& device,
            Ant::Math::LinearColor baseColor,
            const Ant::Asset::TextureAsset* albedoTexture,
            std::uint64_t revision,
            std::string debugName);
        bool InitRHI(Ant::RHI::IRHIDevice& device) override;
        void ReleaseRHI() noexcept override;

        Ant::Math::LinearColor m_BaseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f);
        Ant::RHI::MaterialBinding m_Binding;
        Ant::UniquePtr<Ant::RHI::IRHITexture> m_AlbedoTexture;
        Ant::UniquePtr<Ant::RHI::IRHISampler> m_AlbedoSampler;
        std::uint64_t m_Revision = 0;

        Ant::Math::LinearColor m_StagedBaseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f);
        Ant::UniquePtr<Ant::RHI::IRHITexture> m_StagedAlbedoTexture;
        Ant::UniquePtr<Ant::RHI::IRHISampler> m_StagedAlbedoSampler;
        std::uint64_t m_StagedRevision = 0;
    };
}
