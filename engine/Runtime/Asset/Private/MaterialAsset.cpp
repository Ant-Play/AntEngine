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
        AssetReference ormTextureReference)
        : m_BaseColor(baseColor)
        , m_Surface(surface)
        , m_TextureReferences{std::move(albedoTextureReference),
            std::move(normalTextureReference), std::move(ormTextureReference)}
        , m_LoadedTextureHandles{loadedAlbedoTextureHandle, {}, {}}
        , m_DebugName(std::move(debugName))
    {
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
