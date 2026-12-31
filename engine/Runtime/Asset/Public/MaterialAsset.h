#pragma once

#include "AssetHandle.h"
#include "AssetReference.h"
#include "Math/Color.h"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace Ant::Asset
{
    inline constexpr int LatestMaterialFileVersion = 16;

    enum class MaterialTextureSlot : std::size_t
    {
        Albedo,
        Normal,
        Orm,
    };

    inline constexpr std::array MaterialTextureSlots{
        MaterialTextureSlot::Albedo, MaterialTextureSlot::Normal, MaterialTextureSlot::Orm};

    enum class MaterialOverride : std::uint32_t
    {
        None = 0,
        BaseColor = 1u << 0,
        AlbedoTexture = 1u << 1,
        NormalTexture = 1u << 2,
        OrmTexture = 1u << 3,
        Metallic = 1u << 4,
        Roughness = 1u << 5,
        NormalScale = 1u << 6,
        Emissive = 1u << 7,
        AlphaMode = 1u << 8,
        AlphaCutoff = 1u << 9,
        DoubleSided = 1u << 10,
        SpecularFactor = 1u << 11,
        SpecularColor = 1u << 12,
        ClearcoatFactor = 1u << 13,
        ClearcoatRoughness = 1u << 14,
        DiffuseWrap = 1u << 15,
        FabricSheen = 1u << 16,
        FiberAnisotropy = 1u << 17,
        IrisDepth = 1u << 18,
        GlassThickness = 1u << 19,
        GlassIor = 1u << 20,
        SurfaceRipple = 1u << 21,
        VaporDensity = 1u << 22,
        PortraitResponse = 1u << 23,
    };

    inline constexpr std::array MaterialOverrideNames{
        std::pair{std::string_view("BaseColor"), MaterialOverride::BaseColor},
        std::pair{std::string_view("AlbedoTexture"), MaterialOverride::AlbedoTexture},
        std::pair{std::string_view("NormalTexture"), MaterialOverride::NormalTexture},
        std::pair{std::string_view("OrmTexture"), MaterialOverride::OrmTexture},
        std::pair{std::string_view("Metallic"), MaterialOverride::Metallic},
        std::pair{std::string_view("Roughness"), MaterialOverride::Roughness},
        std::pair{std::string_view("NormalScale"), MaterialOverride::NormalScale},
        std::pair{std::string_view("Emissive"), MaterialOverride::Emissive},
        std::pair{std::string_view("AlphaMode"), MaterialOverride::AlphaMode},
        std::pair{std::string_view("AlphaCutoff"), MaterialOverride::AlphaCutoff},
        std::pair{std::string_view("DoubleSided"), MaterialOverride::DoubleSided},
        std::pair{std::string_view("SpecularFactor"), MaterialOverride::SpecularFactor},
        std::pair{std::string_view("SpecularColor"), MaterialOverride::SpecularColor},
        std::pair{std::string_view("ClearcoatFactor"), MaterialOverride::ClearcoatFactor},
        std::pair{std::string_view("ClearcoatRoughness"), MaterialOverride::ClearcoatRoughness},
        std::pair{std::string_view("DiffuseWrap"), MaterialOverride::DiffuseWrap},
        std::pair{std::string_view("FabricSheen"), MaterialOverride::FabricSheen},
        std::pair{std::string_view("FiberAnisotropy"), MaterialOverride::FiberAnisotropy},
        std::pair{std::string_view("IrisDepth"), MaterialOverride::IrisDepth},
        std::pair{std::string_view("GlassThickness"), MaterialOverride::GlassThickness},
        std::pair{std::string_view("GlassIor"), MaterialOverride::GlassIor},
        std::pair{std::string_view("SurfaceRipple"), MaterialOverride::SurfaceRipple},
        std::pair{std::string_view("VaporDensity"), MaterialOverride::VaporDensity},
        std::pair{std::string_view("PortraitResponse"), MaterialOverride::PortraitResponse},
    };

    [[nodiscard]] constexpr bool HasMaterialOverride(MaterialOverride mask, MaterialOverride field) noexcept
    {
        return (static_cast<std::uint32_t>(mask) & static_cast<std::uint32_t>(field)) != 0;
    }

    [[nodiscard]] constexpr MaterialOverride SetMaterialOverrideFlag(
        MaterialOverride mask, MaterialOverride field, bool enabled) noexcept
    {
        const auto flags = static_cast<std::uint32_t>(mask);
        const auto bit = static_cast<std::uint32_t>(field);
        return static_cast<MaterialOverride>(enabled ? flags | bit : flags & ~bit);
    }

    struct MaterialSurfaceParameters
    {
        float m_Metallic = 0.0f;
        float m_Roughness = 0.5f;
        float m_NormalScale = 1.0f;
        Ant::Math::LinearColor m_Emissive = Ant::Math::LinearColor(0.0f, 0.0f, 0.0f, 1.0f);
        bool m_bAlphaMasked = false;
        float m_AlphaCutoff = 0.5f;
        bool m_bDoubleSided = false;
        bool m_bThinGlass = false;
        float m_SpecularFactor = 1.0f;
        Ant::Math::LinearColor m_SpecularColor{1, 1, 1, 1};
        float m_ClearcoatFactor = 0.0f;
        float m_ClearcoatRoughness = 0.0f;
        float m_DiffuseWrap = 0.0f;
        float m_FabricSheen = 0.0f;
        float m_FiberAnisotropy = 0.0f; // Longitudinal highlights along increasing texture V.
        float m_IrisDepth = 0.0f; // Normalised optical depth, 1 corresponds to 2.8 mm on a 34 mm eye chart.
        // Optical path in metres, index of refraction, ripple strength and steam density.
        float m_GlassThickness = 0.0f;
        float m_GlassIor = 1.5f;
        float m_SurfaceRipple = 0.0f;
        float m_VaporDensity = 0.0f;
        float m_PortraitResponse = 0.0f;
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
            AssetReference ormTextureReference = {},
            AssetReference parent = {},
            MaterialOverride overrides = MaterialOverride::None);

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
        const AssetReference& GetParent() const noexcept { return m_Parent; }
        MaterialOverride GetOverrides() const noexcept { return m_Overrides; }
        // Resolve authored values against an effective parent. Runtime bindings are assigned on publication.
        [[nodiscard]] MaterialAsset WithResolvedParent(const MaterialAsset& parent) const;

    private:
        friend class AssetManager;
        void ApplyParent(const MaterialAsset& parent);

        Ant::Math::LinearColor m_BaseColor;
        MaterialSurfaceParameters m_Surface;
        std::array<AssetReference, MaterialTextureSlots.size()> m_TextureReferences;
        std::array<AssetHandle, MaterialTextureSlots.size()> m_LoadedTextureHandles;
        std::string m_DebugName;
        AssetReference m_Parent;
        MaterialOverride m_Overrides = MaterialOverride::None;
    };
}
