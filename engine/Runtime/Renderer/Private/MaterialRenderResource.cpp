#include "MaterialRenderResource.h"

#include "Logging/Log.h"
#include "MaterialAsset.h"
#include "TextureAsset.h"

#include <utility>
#include <vector>

namespace Ant::Render
{
    ANT_DEFINE_LOG_CATEGORY_STATIC(LogMaterialResource, Log, VeryVerbose);

    namespace
    {
        constexpr std::array SlotNames{"Albedo", "Normal", "ORM"};
        constexpr std::array SlotFlags{Ant::RHI::MaterialBindingFlags::HasAlbedoTexture,
            Ant::RHI::MaterialBindingFlags::HasNormalTexture, Ant::RHI::MaterialBindingFlags::HasOrmTexture};
        constexpr std::array BindingSlots{&Ant::RHI::MaterialBinding::m_BaseColor,
            &Ant::RHI::MaterialBinding::m_Normal, &Ant::RHI::MaterialBinding::m_Orm};
        static_assert(SlotNames.size() == Ant::Asset::MaterialTextureSlots.size());

        Ant::RHI::Format ToRHIFormat(Ant::Asset::TexturePixelFormat format) noexcept
        {
            using Ant::Asset::TexturePixelFormat;
            switch (format)
            {
            case TexturePixelFormat::R8G8B8A8Unorm: return Ant::RHI::Format::R8G8B8A8Unorm;
            case TexturePixelFormat::R8G8B8A8Srgb: return Ant::RHI::Format::R8G8B8A8Srgb;
            default: return Ant::RHI::Format::Unknown;
            }
        }
    }

    Ant::UniquePtr<Ant::RHI::IRHITexture> UploadSampledTexture(
        Ant::RHI::IRHIDevice& device, const Ant::Asset::TextureAsset& texture, std::string debugName)
    {
        std::vector<Ant::RHI::TextureSubresourceData> subresources;
        subresources.reserve(texture.GetMips().size());
        for (const auto& mip : texture.GetMips())
            subresources.push_back({mip.m_Pixels.data(), mip.m_Pixels.size(), mip.m_RowPitchInBytes});
        const Ant::RHI::TextureDesc desc{
            .m_Width = texture.GetWidth(),
            .m_Height = texture.GetHeight(),
            .m_Format = ToRHIFormat(texture.GetFormat()),
            .m_Usage = Ant::RHI::TextureUsage::ShaderResource,
            .m_DebugName = texture.GetDebugName().empty() ? std::move(debugName) : texture.GetDebugName(),
            .m_MipLevels = subresources.empty() ? 1u : static_cast<std::uint32_t>(subresources.size()),
        };
        const Ant::RHI::TextureInitialData data{
            .m_Data = texture.GetPixels().data(),
            .m_SizeInBytes = texture.GetPixels().size(),
            .m_RowPitchInBytes = texture.GetRowPitchInBytes(),
            .m_Subresources = subresources,
        };
        return device.CreateTexture(desc, &data);
    }

    bool MaterialRenderResource::Init(
        Ant::RHI::IRHIDevice& device,
        const Ant::Asset::MaterialAsset& material,
        std::uint64_t revision,
        std::string debugName)
    {
        return Init(device, material, MaterialTextureSet{}, revision, std::move(debugName));
    }

    bool MaterialRenderResource::Init(
        Ant::RHI::IRHIDevice& device,
        const Ant::Asset::MaterialAsset& material,
        const Ant::Asset::TextureAsset* albedoTexture,
        std::uint64_t revision,
        std::string debugName)
    {
        return Init(device, material, MaterialTextureSet{.m_Albedo = albedoTexture}, revision, std::move(debugName));
    }

    bool MaterialRenderResource::Init(
        Ant::RHI::IRHIDevice& device,
        const Ant::Asset::MaterialAsset& material,
        const MaterialTextureSet& textures,
        std::uint64_t revision,
        std::string debugName)
    {
        const std::array sources{textures.m_Albedo, textures.m_Normal, textures.m_Orm};
        const auto& surface = material.GetSurfaceParameters();
        ResourceData data;
        data.m_BaseColor = material.GetBaseColor();
        data.m_Revision = revision;
        data.m_Binding.m_Metallic = surface.m_Metallic;
        data.m_Binding.m_Roughness = surface.m_Roughness;
        data.m_Binding.m_NormalScale = surface.m_NormalScale;
        data.m_Binding.m_Emissive[0] = surface.m_Emissive.R();
        data.m_Binding.m_Emissive[1] = surface.m_Emissive.G();
        data.m_Binding.m_Emissive[2] = surface.m_Emissive.B();

        for (const auto slot : Ant::Asset::MaterialTextureSlots)
        {
            const auto index = static_cast<std::size_t>(slot);
            const auto* texture = sources[index];
            if (texture == nullptr)
            {
                const auto& reference = material.GetTextureReference(slot);
                if (reference.IsValid())
                {
                    ANT_LOG(LogMaterialResource, Warning, "{}: missing {} texture {}",
                        debugName, SlotNames[index], reference.ToSerializedString());
                    data.m_BaseColor = Ant::Math::LinearColor(1.0f, 0.0f, 1.0f, 1.0f);
                    data.m_Binding.m_Emissive[0] = 1.0f;
                    data.m_Binding.m_Emissive[1] = 0.0f;
                    data.m_Binding.m_Emissive[2] = 1.0f;
                }
                continue;
            }

            auto& resource = data.m_Textures[index];
            resource = UploadSampledTexture(device, *texture, debugName + "." + SlotNames[index]);
            if (resource == nullptr || resource->GetDefaultShaderResourceView() == nullptr)
            {
                return false;
            }
            (data.m_Binding.*BindingSlots[index]).m_View = resource->GetDefaultShaderResourceView();
            data.m_Binding.m_Flags = data.m_Binding.m_Flags | SlotFlags[index];
        }

        if (data.m_Binding.m_Flags != Ant::RHI::MaterialBindingFlags::None)
        {
            data.m_Sampler = device.CreateSampler(Ant::RHI::SamplerDesc{
                .m_Filter = Ant::RHI::SamplerFilter::Linear,
                .m_AddressU = Ant::RHI::SamplerAddressMode::Wrap,
                .m_AddressV = Ant::RHI::SamplerAddressMode::Wrap,
                .m_DebugName = debugName + ".Sampler",
            });
            if (data.m_Sampler == nullptr)
            {
                return false;
            }
            for (const auto member : BindingSlots)
            {
                auto& binding = data.m_Binding.*member;
                if (binding.m_View != nullptr)
                {
                    binding.m_Sampler = data.m_Sampler.get();
                }
            }
        }

        return Publish(device, std::move(data), std::move(debugName));
    }

    bool MaterialRenderResource::InitFallback(
        Ant::RHI::IRHIDevice& device,
        const Ant::Math::LinearColor& baseColor,
        std::uint64_t revision,
        std::string debugName)
    {
        ResourceData data;
        data.m_BaseColor = baseColor;
        data.m_Revision = revision;
        return Publish(device, std::move(data), std::move(debugName));
    }

    bool MaterialRenderResource::Publish(
        Ant::RHI::IRHIDevice& device, ResourceData data, std::string debugName)
    {
        SetDebugName(std::move(debugName));
        ReleaseResource();
        m_Staged = std::move(data);
        return InitResource(device);
    }

    void MaterialRenderResource::Reset() noexcept
    {
        ReleaseResource();
    }

    bool MaterialRenderResource::IsValid() const noexcept
    {
        return IsInitialized();
    }

    const Ant::Math::LinearColor& MaterialRenderResource::GetBaseColor() const noexcept
    {
        return m_Data.m_BaseColor;
    }

    const Ant::RHI::MaterialBinding& MaterialRenderResource::GetBinding() const noexcept
    {
        return m_Data.m_Binding;
    }

    std::uint64_t MaterialRenderResource::GetRevision() const noexcept
    {
        return m_Data.m_Revision;
    }

    bool MaterialRenderResource::HasAlbedoTexture() const noexcept
    {
        return Ant::RHI::HasMaterialBindingFlag(
            m_Data.m_Binding.m_Flags, Ant::RHI::MaterialBindingFlags::HasAlbedoTexture);
    }

    bool MaterialRenderResource::InitRHI(Ant::RHI::IRHIDevice&)
    {
        m_Data = std::move(m_Staged);
        m_Staged = {};
        return true;
    }

    void MaterialRenderResource::ReleaseRHI() noexcept
    {
        m_Data = {};
        m_Staged = {};
    }
}
