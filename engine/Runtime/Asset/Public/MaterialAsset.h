#pragma once

#include "AssetHandle.h"
#include "AssetReference.h"
#include "Math/Color.h"

#include <string>

namespace Ant::Asset
{
    class MaterialAsset final
    {
    public:
        explicit MaterialAsset(
            Ant::Math::LinearColor baseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f),
            AssetReference albedoTextureReference = {},
            AssetHandle loadedAlbedoTextureHandle = {},
            std::string debugName = {});

        const Ant::Math::LinearColor& GetBaseColor() const noexcept;
        const AssetReference& GetAlbedoTextureReference() const noexcept;
        AssetHandle GetLoadedAlbedoTextureHandle() const noexcept;
        void SetLoadedAlbedoTextureHandle(AssetHandle handle) noexcept;
        const std::string& GetDebugName() const noexcept;

    private:
        Ant::Math::LinearColor m_BaseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f);
        AssetReference m_AlbedoTextureReference;
        AssetHandle m_LoadedAlbedoTextureHandle;
        std::string m_DebugName;
    };
}
