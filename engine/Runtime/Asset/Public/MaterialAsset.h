#pragma once

#include "Math/Color.h"
#include "Templates/SharedPtr.h"

#include <string>

namespace Ant::Asset
{
    class TextureAsset;

    class MaterialAsset final
    {
    public:
        explicit MaterialAsset(
            Ant::Math::LinearColor baseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f),
            Ant::SharedPtr<const TextureAsset> albedoTexture = nullptr,
            std::string debugName = {});

        const Ant::Math::LinearColor& GetBaseColor() const noexcept;
        Ant::SharedPtr<const TextureAsset> GetAlbedoTexture() const noexcept;
        const std::string& GetDebugName() const noexcept;

    private:
        Ant::Math::LinearColor m_BaseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f);
        Ant::SharedPtr<const TextureAsset> m_AlbedoTexture;
        std::string m_DebugName;
    };
}
