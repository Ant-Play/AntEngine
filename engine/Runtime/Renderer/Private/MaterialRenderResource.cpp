#include "MaterialRenderResource.h"

#include "MaterialAsset.h"
#include "TextureAsset.h"

#include <utility>

namespace Ant::Render
{
    namespace
    {
        Ant::RHI::Format ToRHIFormat(Ant::Asset::TexturePixelFormat format) noexcept
        {
            switch (format)
            {
            case Ant::Asset::TexturePixelFormat::R8G8B8A8Unorm:
                return Ant::RHI::Format::R8G8B8A8Unorm;
            default:
                return Ant::RHI::Format::Unknown;
            }
        }
    }

    bool MaterialRenderResource::Init(
        Ant::RHI::IRHIDevice& device,
        const Ant::Asset::MaterialAsset& material,
        std::uint64_t revision,
        std::string debugName)
    {
        return Init(device, material, nullptr, revision, std::move(debugName));
    }

    bool MaterialRenderResource::Init(
        Ant::RHI::IRHIDevice& device,
        const Ant::Asset::MaterialAsset& material,
        const Ant::Asset::TextureAsset* albedoTexture,
        std::uint64_t revision,
        std::string debugName)
    {
        return InitFromData(
            device,
            material.GetBaseColor(),
            albedoTexture,
            revision,
            std::move(debugName));
    }

    bool MaterialRenderResource::InitFallback(
        Ant::RHI::IRHIDevice& device,
        const Ant::Math::LinearColor& baseColor,
        std::uint64_t revision,
        std::string debugName)
    {
        return InitFromData(
            device,
            baseColor,
            nullptr,
            revision,
            std::move(debugName));
    }

    bool MaterialRenderResource::InitFromData(
        Ant::RHI::IRHIDevice& device,
        Ant::Math::LinearColor baseColor,
        const Ant::Asset::TextureAsset* albedoTexture,
        std::uint64_t revision,
        std::string debugName)
    {
        Ant::UniquePtr<Ant::RHI::IRHITexture> stagedTexture;
        Ant::UniquePtr<Ant::RHI::IRHISampler> stagedSampler;
        if (albedoTexture != nullptr)
        {
            const Ant::RHI::TextureDesc textureDesc{
                .m_Width = albedoTexture->GetWidth(),
                .m_Height = albedoTexture->GetHeight(),
                .m_Format = ToRHIFormat(albedoTexture->GetFormat()),
                .m_Usage = Ant::RHI::TextureUsage::ShaderResource,
                .m_DebugName = albedoTexture->GetDebugName().empty()
                    ? debugName + ".Albedo"
                    : albedoTexture->GetDebugName(),
            };
            const Ant::RHI::TextureInitialData initialData{
                .m_Data = albedoTexture->GetPixels().data(),
                .m_SizeInBytes = static_cast<std::uint64_t>(albedoTexture->GetPixels().size()),
                .m_RowPitchInBytes = albedoTexture->GetRowPitchInBytes(),
            };
            stagedTexture = device.CreateTexture(textureDesc, &initialData);
            if (stagedTexture == nullptr)
            {
                return false;
            }

            stagedSampler = device.CreateSampler(Ant::RHI::SamplerDesc{
                .m_Filter = Ant::RHI::SamplerFilter::Linear,
                .m_AddressU = Ant::RHI::SamplerAddressMode::Wrap,
                .m_AddressV = Ant::RHI::SamplerAddressMode::Wrap,
                .m_DebugName = debugName + ".AlbedoSampler",
            });
            if (stagedSampler == nullptr)
            {
                return false;
            }
        }

        SetDebugName(std::move(debugName));
        ReleaseResource();
        m_StagedBaseColor = baseColor;
        m_StagedRevision = revision;
        m_StagedAlbedoTexture = std::move(stagedTexture);
        m_StagedAlbedoSampler = std::move(stagedSampler);
        if (!InitResource(device))
        {
            m_StagedAlbedoSampler.reset();
            m_StagedAlbedoTexture.reset();
            m_StagedRevision = 0;
            return false;
        }

        return true;
    }

    void MaterialRenderResource::Reset() noexcept
    {
        ReleaseResource();
        ReleaseRHI();
    }

    bool MaterialRenderResource::IsValid() const noexcept
    {
        return IsInitialized();
    }

    const Ant::Math::LinearColor& MaterialRenderResource::GetBaseColor() const noexcept
    {
        return m_BaseColor;
    }

    const Ant::RHI::MaterialBinding& MaterialRenderResource::GetBinding() const noexcept
    {
        return m_Binding;
    }

    std::uint64_t MaterialRenderResource::GetRevision() const noexcept
    {
        return m_Revision;
    }

    bool MaterialRenderResource::HasAlbedoTexture() const noexcept
    {
        return Ant::RHI::HasMaterialBindingFlag(
            m_Binding.m_Flags,
            Ant::RHI::MaterialBindingFlags::HasAlbedoTexture);
    }

    bool MaterialRenderResource::InitRHI(Ant::RHI::IRHIDevice&)
    {
        m_BaseColor = m_StagedBaseColor;
        m_Revision = m_StagedRevision;
        m_AlbedoTexture = std::move(m_StagedAlbedoTexture);
        m_AlbedoSampler = std::move(m_StagedAlbedoSampler);
        m_Binding = {};
        if (m_AlbedoTexture != nullptr)
        {
            m_Binding = Ant::RHI::MaterialBinding{
                .m_BaseColor = Ant::RHI::SampledTextureBinding{
                    .m_View = m_AlbedoTexture->GetDefaultShaderResourceView(),
                    .m_Sampler = m_AlbedoSampler.get(),
                },
                .m_Flags = Ant::RHI::MaterialBindingFlags::HasAlbedoTexture,
            };
        }
        return true;
    }

    void MaterialRenderResource::ReleaseRHI() noexcept
    {
        m_Binding = {};
        m_Revision = 0;
        m_AlbedoSampler.reset();
        m_AlbedoTexture.reset();
        m_StagedAlbedoSampler.reset();
        m_StagedAlbedoTexture.reset();
        m_StagedRevision = 0;
    }
}
