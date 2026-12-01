#pragma once

#include "AssetHandle.h"
#include "AssetReference.h"
#include "Math/Color.h"

#include <array>
#include <string>

namespace Ant::Asset
{
    enum class MaterialTextureSlot : std::size_t
    {
        Albedo,
        Normal,
        Orm,
    };

    inline constexpr std::array MaterialTextureSlots{
        MaterialTextureSlot::Albedo, MaterialTextureSlot::Normal, MaterialTextureSlot::Orm};

    struct MaterialSurfaceParameters
    {
        float m_Metallic = 0.0f;
        float m_Roughness = 0.5f;
        float m_NormalScale = 1.0f;
        Ant::Math::LinearColor m_Emissive = Ant::Math::LinearColor(0.0f, 0.0f, 0.0f, 1.0f);
    };

    class MaterialAsset final
    {
    public:
        explicit MaterialAsset(
            Ant::Math::LinearColor baseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f),
            AssetReference albedoTextureReference = {},
            AssetHandle loadedAlbedoTextureHandle = {},
            std::string debugName = {},
            MaterialSurfaceParameters surface = {},
            AssetReference normalTextureReference = {},
            AssetReference ormTextureReference = {});

        const Ant::Math::LinearColor& GetBaseColor() const noexcept;
        const MaterialSurfaceParameters& GetSurfaceParameters() const noexcept;
        const AssetReference& GetTextureReference(MaterialTextureSlot slot) const noexcept;
        AssetHandle GetLoadedTextureHandle(MaterialTextureSlot slot) const noexcept;
        void SetLoadedTextureHandle(MaterialTextureSlot slot, AssetHandle handle) noexcept;
        void ClearLoadedTextureHandles() noexcept;
        bool HasLoadedTextureHandles() const noexcept;
        static std::uint64_t GetBindingEpoch() noexcept;
        const AssetReference& GetAlbedoTextureReference() const noexcept;
        AssetHandle GetLoadedAlbedoTextureHandle() const noexcept;
        void SetLoadedAlbedoTextureHandle(AssetHandle handle) noexcept;
        const std::string& GetDebugName() const noexcept;

    private:
        friend class AssetManager;

        Ant::Math::LinearColor m_BaseColor;
        MaterialSurfaceParameters m_Surface;
        std::array<AssetReference, MaterialTextureSlots.size()> m_TextureReferences;
        std::array<AssetHandle, MaterialTextureSlots.size()> m_LoadedTextureHandles;
        std::string m_DebugName;
    };
}
