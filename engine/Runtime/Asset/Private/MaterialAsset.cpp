#include "MaterialAsset.h"

#include <utility>

namespace Ant::Asset
{
    MaterialAsset::MaterialAsset(
        Ant::Math::LinearColor baseColor,
        Ant::SharedPtr<const TextureAsset> albedoTexture,
        std::string debugName)
        : m_BaseColor(baseColor)
        , m_AlbedoTexture(std::move(albedoTexture))
        , m_DebugName(std::move(debugName))
    {
    }

    const Ant::Math::LinearColor& MaterialAsset::GetBaseColor() const noexcept
    {
        return m_BaseColor;
    }

    Ant::SharedPtr<const TextureAsset> MaterialAsset::GetAlbedoTexture() const noexcept
    {
        return m_AlbedoTexture;
    }

    const std::string& MaterialAsset::GetDebugName() const noexcept
    {
        return m_DebugName;
    }
}
