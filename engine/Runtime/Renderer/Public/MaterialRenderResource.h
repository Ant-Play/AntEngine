#pragma once

#include "RenderResource.h"

#include "Math/Color.h"
#include "RHIDevice.h"
#include "Templates/UniquePtr.h"

#include <array>
#include <cstdint>
#include <string>

namespace Ant::Asset
{
    class MaterialAsset;
    class TextureAsset;
}

namespace Ant::Render
{
    [[nodiscard]] Ant::UniquePtr<Ant::RHI::IRHITexture> UploadSampledTexture(
        Ant::RHI::IRHIDevice& device, const Ant::Asset::TextureAsset& texture, std::string debugName);

    struct MaterialTextureSet
    {
        const Ant::Asset::TextureAsset* m_Albedo = nullptr;
        const Ant::Asset::TextureAsset* m_Normal = nullptr;
        const Ant::Asset::TextureAsset* m_Orm = nullptr;
    };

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
        bool Init(
            Ant::RHI::IRHIDevice& device,
            const Ant::Asset::MaterialAsset& material,
            const MaterialTextureSet& textures,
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
        struct ResourceData
        {
            Ant::Math::LinearColor m_BaseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f);
            std::uint64_t m_Revision = 0;
            Ant::RHI::MaterialBinding m_Binding;
            std::array<Ant::UniquePtr<Ant::RHI::IRHITexture>, 3> m_Textures;
            Ant::UniquePtr<Ant::RHI::IRHISampler> m_Sampler;
        };

        bool Publish(Ant::RHI::IRHIDevice& device, ResourceData data, std::string debugName);
        bool InitRHI(Ant::RHI::IRHIDevice& device) override;
        void ReleaseRHI() noexcept override;

        ResourceData m_Data;
        ResourceData m_Staged;
    };
}
