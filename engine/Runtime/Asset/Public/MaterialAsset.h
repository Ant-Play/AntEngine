#pragma once

#include "Math/Color.h"

#include <memory>
#include <string>

namespace Ant::Asset
{
    class TextureAsset;

    class MaterialAsset final
    {
    public:
        explicit MaterialAsset(
            Ant::Math::LinearColor baseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f),
            std::shared_ptr<const TextureAsset> albedoTexture = nullptr,
            std::string debugName = {});

        const Ant::Math::LinearColor& GetBaseColor() const noexcept;
        std::shared_ptr<const TextureAsset> GetAlbedoTexture() const noexcept;
        const std::string& GetDebugName() const noexcept;

    private:
        Ant::Math::LinearColor m_BaseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f);
        std::shared_ptr<const TextureAsset> m_AlbedoTexture;
        std::string m_DebugName;
    };
}
