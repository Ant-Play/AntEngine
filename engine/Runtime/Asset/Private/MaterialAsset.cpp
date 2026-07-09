#include "MaterialAsset.h"

#include <utility>

namespace Ant::Asset
{
    MaterialAsset::MaterialAsset(
        Ant::Math::LinearColor baseColor,
        AssetReference albedoTextureReference,
        AssetHandle loadedAlbedoTextureHandle,
        std::string debugName)
        : m_BaseColor(baseColor)
        , m_AlbedoTextureReference(std::move(albedoTextureReference))
        , m_LoadedAlbedoTextureHandle(loadedAlbedoTextureHandle)
        , m_DebugName(std::move(debugName))
    {
    }

    const Ant::Math::LinearColor& MaterialAsset::GetBaseColor() const noexcept
    {
        return m_BaseColor;
    }

    const AssetReference& MaterialAsset::GetAlbedoTextureReference() const noexcept
    {
        return m_AlbedoTextureReference;
    }

    AssetHandle MaterialAsset::GetLoadedAlbedoTextureHandle() const noexcept
    {
        return m_LoadedAlbedoTextureHandle;
    }

    void MaterialAsset::SetLoadedAlbedoTextureHandle(AssetHandle handle) noexcept
    {
        m_LoadedAlbedoTextureHandle = handle;
    }

    const std::string& MaterialAsset::GetDebugName() const noexcept
    {
        return m_DebugName;
    }
}
