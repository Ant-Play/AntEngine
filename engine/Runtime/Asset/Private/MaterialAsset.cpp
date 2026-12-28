#include "MaterialAsset.h"

#include <algorithm>
#include <atomic>
#include <utility>

namespace Ant::Asset
{
    namespace
    {
        std::atomic<std::uint64_t> BindingEpoch{1};
    }

    MaterialAsset::MaterialAsset(
        Ant::Math::LinearColor baseColor,
        AssetReference albedoTextureReference,
        AssetHandle loadedAlbedoTextureHandle,
        std::string debugName,
        MaterialSurfaceParameters surface,
        AssetReference normalTextureReference,
        AssetReference ormTextureReference,
        AssetReference parent,
        MaterialOverride overrides)
        : m_BaseColor(baseColor)
        , m_Surface(surface)
        , m_TextureReferences{std::move(albedoTextureReference),
            std::move(normalTextureReference), std::move(ormTextureReference)}
        , m_LoadedTextureHandles{loadedAlbedoTextureHandle, {}, {}}
        , m_DebugName(std::move(debugName))
        , m_Parent(std::move(parent))
        , m_Overrides(overrides)
    {
    }

    MaterialAsset MaterialAsset::WithResolvedParent(const MaterialAsset& parent) const
    {
        MaterialAsset effective(*this);
        effective.ApplyParent(parent);
        effective.m_LoadedTextureHandles = {};
        return effective;
    }

    void MaterialAsset::ApplyParent(const MaterialAsset& parent)
    {
        const auto inherit = [this](MaterialOverride flag, auto& value, const auto& inherited) {
            if (!HasMaterialOverride(m_Overrides, flag))
                value = inherited;
        };
        inherit(MaterialOverride::BaseColor, m_BaseColor, parent.m_BaseColor);
        constexpr std::array textures{MaterialOverride::AlbedoTexture, MaterialOverride::NormalTexture,
            MaterialOverride::OrmTexture};
        for (std::size_t slot = 0; slot < textures.size(); ++slot)
            inherit(textures[slot], m_TextureReferences[slot], parent.m_TextureReferences[slot]);
        inherit(MaterialOverride::Metallic, m_Surface.m_Metallic, parent.m_Surface.m_Metallic);
        inherit(MaterialOverride::Roughness, m_Surface.m_Roughness, parent.m_Surface.m_Roughness);
        inherit(MaterialOverride::NormalScale, m_Surface.m_NormalScale, parent.m_Surface.m_NormalScale);
        inherit(MaterialOverride::Emissive, m_Surface.m_Emissive, parent.m_Surface.m_Emissive);
        inherit(MaterialOverride::AlphaMode, m_Surface.m_bAlphaMasked, parent.m_Surface.m_bAlphaMasked);
        inherit(MaterialOverride::AlphaMode, m_Surface.m_bThinGlass, parent.m_Surface.m_bThinGlass);
        inherit(MaterialOverride::AlphaCutoff, m_Surface.m_AlphaCutoff, parent.m_Surface.m_AlphaCutoff);
        inherit(MaterialOverride::DoubleSided, m_Surface.m_bDoubleSided, parent.m_Surface.m_bDoubleSided);
        inherit(MaterialOverride::SpecularFactor, m_Surface.m_SpecularFactor, parent.m_Surface.m_SpecularFactor);
        inherit(MaterialOverride::SpecularColor, m_Surface.m_SpecularColor, parent.m_Surface.m_SpecularColor);
        inherit(MaterialOverride::ClearcoatFactor, m_Surface.m_ClearcoatFactor, parent.m_Surface.m_ClearcoatFactor);
        inherit(MaterialOverride::ClearcoatRoughness, m_Surface.m_ClearcoatRoughness, parent.m_Surface.m_ClearcoatRoughness);
        inherit(MaterialOverride::DiffuseWrap, m_Surface.m_DiffuseWrap, parent.m_Surface.m_DiffuseWrap);
        inherit(MaterialOverride::FabricSheen, m_Surface.m_FabricSheen, parent.m_Surface.m_FabricSheen);
        inherit(MaterialOverride::FiberAnisotropy, m_Surface.m_FiberAnisotropy, parent.m_Surface.m_FiberAnisotropy);
        inherit(MaterialOverride::IrisDepth, m_Surface.m_IrisDepth, parent.m_Surface.m_IrisDepth);
        inherit(MaterialOverride::GlassThickness, m_Surface.m_GlassThickness, parent.m_Surface.m_GlassThickness);
        inherit(MaterialOverride::GlassIor, m_Surface.m_GlassIor, parent.m_Surface.m_GlassIor);
        inherit(MaterialOverride::SurfaceRipple, m_Surface.m_SurfaceRipple, parent.m_Surface.m_SurfaceRipple);
        inherit(MaterialOverride::VaporDensity, m_Surface.m_VaporDensity, parent.m_Surface.m_VaporDensity);
        inherit(MaterialOverride::PortraitResponse, m_Surface.m_PortraitResponse, parent.m_Surface.m_PortraitResponse);
    }

    const Ant::Math::LinearColor& MaterialAsset::GetBaseColor() const noexcept
    {
        return m_BaseColor;
    }

    const MaterialSurfaceParameters& MaterialAsset::GetSurfaceParameters() const noexcept
    {
        return m_Surface;
    }

    const AssetReference& MaterialAsset::GetTextureReference(MaterialTextureSlot slot) const noexcept
    {
        return m_TextureReferences[static_cast<std::size_t>(slot)];
    }

    AssetHandle MaterialAsset::GetLoadedTextureHandle(MaterialTextureSlot slot) const noexcept
    {
        return m_LoadedTextureHandles[static_cast<std::size_t>(slot)];
    }

    void MaterialAsset::SetLoadedTextureHandle(MaterialTextureSlot slot, AssetHandle handle) noexcept
    {
        auto& current = m_LoadedTextureHandles[static_cast<std::size_t>(slot)];
        if (current != handle)
        {
            current = handle;
            BindingEpoch.fetch_add(1, std::memory_order_relaxed);
        }
    }

    void MaterialAsset::ClearLoadedTextureHandles() noexcept
    {
        for (const auto slot : MaterialTextureSlots)
        {
            SetLoadedTextureHandle(slot, {});
        }
    }

    bool MaterialAsset::HasLoadedTextureHandles() const noexcept
    {
        return std::ranges::any_of(m_LoadedTextureHandles, [](AssetHandle handle) { return handle.IsValid(); });
    }

    std::uint64_t MaterialAsset::GetBindingEpoch() noexcept
    {
        return BindingEpoch.load(std::memory_order_relaxed);
    }

    const AssetReference& MaterialAsset::GetAlbedoTextureReference() const noexcept
    {
        return GetTextureReference(MaterialTextureSlot::Albedo);
    }

    AssetHandle MaterialAsset::GetLoadedAlbedoTextureHandle() const noexcept
    {
        return GetLoadedTextureHandle(MaterialTextureSlot::Albedo);
    }

    void MaterialAsset::SetLoadedAlbedoTextureHandle(AssetHandle handle) noexcept
    {
        SetLoadedTextureHandle(MaterialTextureSlot::Albedo, handle);
    }

    const std::string& MaterialAsset::GetDebugName() const noexcept
    {
        return m_DebugName;
    }
}
