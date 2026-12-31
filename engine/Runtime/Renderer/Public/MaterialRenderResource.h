#pragma once

#include "RenderResource.h"

#include "Math/Color.h"
#include "RHIDevice.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"
#include "TextureAsset.h"

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace Ant::Asset
{
    class MaterialAsset;
    class TextureAsset;
}

namespace Ant::Render
{
    struct RenderPrimitive;
    [[nodiscard]] bool HasShadowCastingSurface(const RenderPrimitive&) noexcept;
    [[nodiscard]] Ant::UniquePtr<Ant::RHI::IRHITexture> UploadSampledTexture(
        Ant::RHI::IRHIDevice& device, const Ant::Asset::TextureAsset& texture, std::string debugName);
    [[nodiscard]] Ant::UniquePtr<Ant::RHI::IRHIStreamedTextureUpload> BeginStreamedSampledTextureUpload(
        Ant::RHI::IRHIDevice& device, const Ant::Asset::TextureAsset& texture, std::string debugName);

    struct MaterialTextureSet
    {
        const Ant::Asset::TextureAsset* m_Albedo = nullptr;
        const Ant::Asset::TextureAsset* m_Normal = nullptr;
        const Ant::Asset::TextureAsset* m_Orm = nullptr;
    };

    // CPU-only estimate used to prepare the same diffuse transfer as the
    // published material while a streaming region still owns its leases.
    [[nodiscard]] Ant::Math::LinearColor EstimateDiffuseTraceColor(const Ant::Asset::MaterialAsset& material,
        const MaterialTextureSet& textures);

    struct SampledTextureRenderResource final
    {
        explicit SampledTextureRenderResource(Ant::UniquePtr<Ant::RHI::IRHITexture> texture)
            : m_Texture(std::move(texture)) {}

        Ant::UniquePtr<Ant::RHI::IRHITexture> m_Texture;
    };

    using MaterialSampledTextures = std::array<Ant::SharedPtr<SampledTextureRenderResource>, 3>;

    using MaterialTraceAlpha = Ant::Asset::TextureTraceAlpha;

    struct MaterialTraceAlphaInitStats
    {
        std::uint64_t m_ExtractedBytes = 0;
        double m_ExtractionMilliseconds = 0;
        bool m_bReusedBackgroundPreparation = false;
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
        bool Init(
            Ant::RHI::IRHIDevice& device,
            const Ant::Asset::MaterialAsset& material,
            const MaterialTextureSet& textures,
            const MaterialSampledTextures& sampled,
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
        // Linear, energy-weighted diffuse reflectance including the ORM metalness channel.
        const Ant::Math::LinearColor& GetDiffuseTraceColor() const noexcept;
        Ant::Math::LinearColor TracePatch(double u, double v, double extent) const noexcept;
        [[nodiscard]] std::span<const Ant::Math::LinearColor> GetTracePatchSamples() const noexcept
        {
            return m_Data.m_TracePatch;
        }
        const MaterialTraceAlpha& GetTraceAlpha() const noexcept;
        const Ant::SharedPtr<const MaterialTraceAlpha>& ShareTraceAlpha() const noexcept;
        [[nodiscard]] const MaterialTraceAlphaInitStats& GetTraceAlphaInitStats() const noexcept
        {
            return m_Data.m_TraceAlphaInitStats;
        }
        const Ant::RHI::MaterialBinding& GetBinding() const noexcept;
        std::uint64_t GetRevision() const noexcept;
        bool HasAlbedoTexture() const noexcept;

    private:
        struct ResourceData
        {
            Ant::Math::LinearColor m_BaseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f);
            Ant::Math::LinearColor m_DiffuseTraceColor;
            std::vector<Ant::Math::LinearColor> m_TracePatch;
            Ant::SharedPtr<const MaterialTraceAlpha> m_TraceAlpha;
            MaterialTraceAlphaInitStats m_TraceAlphaInitStats;
            std::uint64_t m_Revision = 0;
            Ant::RHI::MaterialBinding m_Binding;
            MaterialSampledTextures m_Textures;
            Ant::UniquePtr<Ant::RHI::IRHISampler> m_Sampler;
        };

        bool Publish(Ant::RHI::IRHIDevice& device, ResourceData data, std::string debugName);
        bool InitRHI(Ant::RHI::IRHIDevice& device) override;
        void ReleaseRHI() noexcept override;

        ResourceData m_Data;
        ResourceData m_Staged;
    };
}
