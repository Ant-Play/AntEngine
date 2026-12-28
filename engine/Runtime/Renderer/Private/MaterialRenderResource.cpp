#include "MaterialRenderResource.h"
#include <bit>

#include "Logging/Log.h"
#include "MaterialAsset.h"
#include "RenderScene.h"
#include "TextureAsset.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>
#include <vector>

namespace Ant::Render
{
    ANT_DEFINE_LOG_CATEGORY_STATIC(LogMaterialResource, Log, VeryVerbose);

    bool HasShadowCastingSurface(const RenderPrimitive& primitive) noexcept
    {
        // Use the same caster set for bounds, residency, light caches and raster submission.
        // Secondary sprays never contribute shadow depth, even when the camera selects them.
        if (primitive.m_FoliageSpecies && primitive.m_FoliageLayer > 0)
            return false;
        const auto casts = [](const auto& material) { return !material || !material->GetBinding().m_bThinGlass; };
        return primitive.m_SectionMaterials.empty() ? casts(primitive.m_MaterialResource) :
            std::any_of(primitive.m_SectionMaterials.begin(), primitive.m_SectionMaterials.end(), casts);
    }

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
            case TexturePixelFormat::R16G16B16A16Float: return Ant::RHI::Format::R16G16B16A16Float;
            default: return Ant::RHI::Format::Unknown;
            }
        }

        template <typename CreateTexture>
        auto WithSampledTextureData(const Ant::Asset::TextureAsset& texture, std::string debugName,
            CreateTexture create)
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
            return create(desc, data);
        }

        constexpr std::uint32_t PatchSize = 32;
        static_assert(std::has_single_bit(PatchSize));
        Ant::Math::LinearColor MixPatch(Ant::Math::LinearColor a, Ant::Math::LinearColor b, float t) noexcept
        {
            return {std::lerp(a.R(), b.R(), t), std::lerp(a.G(), b.G(), t),
                std::lerp(a.B(), b.B(), t), std::lerp(a.A(), b.A(), t)};
        }
        Ant::Math::LinearColor DiffuseTraceColor(Ant::Math::LinearColor factor, const MaterialTextureSet& textures,
            float metallic, std::vector<Ant::Math::LinearColor>& patch)
        {
            const auto chooseMip = [](const Ant::Asset::TextureAsset* map) -> const Ant::Asset::TextureMip* {
                if (!map || map->GetBytesPerPixel() != 4 || map->GetMips().empty()) return nullptr;
                const auto& mips = map->GetMips();
                const auto* level = &mips.front();
                for (const auto& mip : mips)
                {
                    if (std::max(mip.m_Width, mip.m_Height) < PatchSize) break;
                    level = &mip;
                }
                return level->m_Width && level->m_Height ? level : nullptr;
            };
            const auto* albedo = chooseMip(textures.m_Albedo);
            const auto* orm = chooseMip(textures.m_Orm);
            const auto toLinear = [](float c) {
                return c <= .04045f ? c / 12.92f : std::pow((c + .055f) / 1.055f, 2.4f);
            };
            // Integrate the product, not the product of two averages. A white
            // metalness factor is only a multiplier when a texture is present.
            const auto size = (albedo || orm) ? PatchSize : 1u;
            if (size > 1) patch.reserve((4u * size * size - 1u)/3u);
            std::array<float, 3> sum{};
            for (std::uint32_t y = 0; y < size; ++y)
                for (std::uint32_t x = 0; x < size; ++x)
                {
                    const auto read = [&](const auto* mip, unsigned channel) {
                        if (!mip) return 1.0f;
                        const auto ix = (2*x + 1) * mip->m_Width / (2 * size);
                        const auto iy = (2*y + 1) * mip->m_Height / (2 * size);
                        const auto offset = static_cast<std::size_t>(iy) * mip->m_RowPitchInBytes + ix * 4;
                        return mip->m_Pixels[offset + channel] / 255.f;
                    };
                    const float diffuse = 1.f - std::clamp(metallic * read(orm, 2), 0.f, 1.f);
                    const float r = factor.R() * toLinear(read(albedo, 0)) * diffuse;
                    const float g = factor.G() * toLinear(read(albedo, 1)) * diffuse;
                    const float b = factor.B() * toLinear(read(albedo, 2)) * diffuse;
                    sum[0] += r;
                    sum[1] += g;
                    sum[2] += b;
                    if (size > 1) patch.emplace_back(r, g, b, factor.A());
                }
            // Filter linear diffuse energy after applying metalness. Never query
            // in-flight virtual pages from the probe update.
            std::size_t start = 0;
            for (auto n = size; n > 1; n >>= 1)
            {
                for (std::uint32_t y = 0; y < n; y += 2)
                    for (std::uint32_t x = 0; x < n; x += 2)
                    {
                        const auto i = start + y*n + x;
                        const auto top = MixPatch(patch[i], patch[i+1], .5f);
                        const auto bottom = MixPatch(patch[i+n], patch[i+n+1], .5f);
                        patch.push_back(MixPatch(top, bottom, .5f));
                    }
                start += n*n;
            }
            const auto weight = 1.f / static_cast<float>(size * size);
            return {sum[0] * weight, sum[1] * weight, sum[2] * weight, factor.A()};
        }
    }

    Ant::Math::LinearColor EstimateDiffuseTraceColor(const Ant::Asset::MaterialAsset& material,
        const MaterialTextureSet& textures)
    {
        std::vector<Ant::Math::LinearColor> patch;
        return DiffuseTraceColor(material.GetBaseColor(), textures, material.GetSurfaceParameters().m_Metallic, patch);
    }

    Ant::Math::LinearColor MaterialRenderResource::TracePatch(double u, double v, double extent) const noexcept
    {
        const auto& average = m_Data.m_DiffuseTraceColor;
        const auto& samples = m_Data.m_TracePatch;
        if (samples.empty() || !std::isfinite(extent) || extent >= 1 || !std::isfinite(u) || !std::isfinite(v))
            return average;
        const float lod = std::log2(std::max(1.f, static_cast<float>(std::max(extent,0.) * PatchSize)));
        const auto level = static_cast<unsigned>(lod);
        const auto filtered = [&](unsigned m) {
            const auto n = std::max(1u, PatchSize >> m);
            const auto start = (PatchSize*PatchSize - n*n)*4u / 3u;
            const auto x = (u - std::floor(u)) * n - .5;
            const auto y = (v - std::floor(v)) * n - .5;
            const auto left = static_cast<int>(std::floor(x));
            const auto top = static_cast<int>(std::floor(y));
            const auto at = [&](int i, int j) {
                return samples[start + (static_cast<unsigned>(j)&(n-1))*n + (static_cast<unsigned>(i)&(n-1))];
            };
            const float t = static_cast<float>(x-left);
            return MixPatch(MixPatch(at(left, top), at(left+1, top), t),
                MixPatch(at(left, top+1), at(left+1, top+1), t), static_cast<float>(y-top));
        };
        const auto first = filtered(level);
        return lod == static_cast<float>(level) ? first : MixPatch(first, filtered(level+1), lod-level);
    }

    Ant::UniquePtr<Ant::RHI::IRHITexture> UploadSampledTexture(
        Ant::RHI::IRHIDevice& device, const Ant::Asset::TextureAsset& texture, std::string debugName)
    {
        return WithSampledTextureData(texture, std::move(debugName), [&](const auto& desc, const auto& data) {
            return device.CreateTexture(desc, &data);
        });
    }

    Ant::UniquePtr<Ant::RHI::IRHIStreamedTextureUpload> BeginStreamedSampledTextureUpload(
        Ant::RHI::IRHIDevice& device, const Ant::Asset::TextureAsset& texture, std::string debugName)
    {
        return WithSampledTextureData(texture, std::move(debugName), [&](const auto& desc, const auto& data) {
            return device.BeginStreamedTextureUpload(desc, data);
        });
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
        return Init(device, material, textures, {}, revision, std::move(debugName));
    }

    bool MaterialRenderResource::Init(
        Ant::RHI::IRHIDevice& device,
        const Ant::Asset::MaterialAsset& material,
        const MaterialTextureSet& textures,
        const MaterialSampledTextures& sampled,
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
        data.m_Binding.m_AlphaCutoff = surface.m_bAlphaMasked ? surface.m_AlphaCutoff : -1.0f;
        data.m_Binding.m_bDoubleSided = surface.m_bDoubleSided;
        data.m_Binding.m_bThinGlass = surface.m_bThinGlass;
        data.m_Binding.m_SpecularFactor = surface.m_SpecularFactor;
        data.m_Binding.m_SpecularColor[0] = surface.m_SpecularColor.R();
        data.m_Binding.m_SpecularColor[1] = surface.m_SpecularColor.G();
        data.m_Binding.m_SpecularColor[2] = surface.m_SpecularColor.B();
        data.m_Binding.m_ClearcoatFactor = surface.m_ClearcoatFactor;
        data.m_Binding.m_ClearcoatRoughness = surface.m_ClearcoatRoughness;
        data.m_Binding.m_DiffuseWrap = surface.m_DiffuseWrap;
        data.m_Binding.m_FabricSheen = surface.m_FabricSheen;
        data.m_Binding.m_FiberAnisotropy = surface.m_FiberAnisotropy;
        data.m_Binding.m_IrisDepth = surface.m_IrisDepth;
        data.m_Binding.m_GlassThickness = surface.m_GlassThickness;
        data.m_Binding.m_GlassIor = surface.m_GlassIor;
        data.m_Binding.m_SurfaceRipple = surface.m_SurfaceRipple;
        data.m_Binding.m_VaporDensity = surface.m_VaporDensity;
        data.m_Binding.m_PortraitResponse = surface.m_PortraitResponse;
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
            resource = sampled[index];
            if (!resource)
                resource = Ant::MakeShared<SampledTextureRenderResource>(
                    UploadSampledTexture(device, *texture, debugName + "." + SlotNames[index]));
            if (!resource->m_Texture || resource->m_Texture->GetDefaultShaderResourceView() == nullptr)
            {
                return false;
            }
            (data.m_Binding.*BindingSlots[index]).m_View = resource->m_Texture->GetDefaultShaderResourceView();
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

        data.m_DiffuseTraceColor = DiffuseTraceColor(data.m_BaseColor, textures, surface.m_Metallic, data.m_TracePatch);
        if (data.m_Binding.m_AlphaCutoff > 0 && textures.m_Albedo && textures.m_Albedo->GetBytesPerPixel() == 4)
        {
            const auto start = std::chrono::steady_clock::now();
            auto alpha = textures.m_Albedo->GetOrExtractTraceAlpha();
            data.m_TraceAlpha = std::move(alpha.m_Alpha);
            data.m_TraceAlphaInitStats = {alpha.m_ExtractedBytes, alpha.m_ExtractedBytes
                ? std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() : 0.0,
                alpha.m_bReusedBackgroundPreparation};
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
        data.m_DiffuseTraceColor = baseColor;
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

    const Ant::Math::LinearColor& MaterialRenderResource::GetDiffuseTraceColor() const noexcept
    {
        return m_Data.m_DiffuseTraceColor;
    }

    const MaterialTraceAlpha& MaterialRenderResource::GetTraceAlpha() const noexcept
    {
        static const MaterialTraceAlpha empty;
        return m_Data.m_TraceAlpha ? *m_Data.m_TraceAlpha : empty;
    }

    const Ant::SharedPtr<const MaterialTraceAlpha>& MaterialRenderResource::ShareTraceAlpha() const noexcept
    {
        return m_Data.m_TraceAlpha;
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
