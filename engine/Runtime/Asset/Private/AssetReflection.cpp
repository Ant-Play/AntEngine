#include "AssetReflection.h"

#include "AssetReference.h"
#include "MaterialAsset.h"
#include "StaticMeshAsset.h"
#include "TextureAsset.h"

#include "PropertyInfo.h"
#include "PropertyValue.h"
#include "TypeId.h"
#include "TypeInfo.h"

namespace Ant::Asset
{
    namespace
    {
        Ant::Reflection::RegistrationResult MergeRegistration(
            Ant::Reflection::RegistrationResult current,
            Ant::Reflection::RegistrationResult next)
        {
            if (!current.m_bSuccess)
            {
                return current;
            }

            return next;
        }
    }

    Ant::Reflection::RegistrationResult RegisterAssetReflection(Ant::Reflection::TypeRegistry& registry)
    {
        Ant::Reflection::RegistrationResult result = Ant::Reflection::RegistrationResult::Success();

        Ant::Reflection::TypeInfo assetReferenceType(
            Ant::Reflection::TypeId::For<AssetReference>(),
            "AssetReference",
            "Asset",
            sizeof(AssetReference));
        assetReferenceType.AddProperty(Ant::Reflection::PropertyInfo(
            "Path",
            Ant::Reflection::PropertyValueType::String,
            Ant::Reflection::PropertyFlags::Editable | Ant::Reflection::PropertyFlags::Serializable,
            Ant::Reflection::PropertyTransactionPolicy::AutomaticValue,
            [](const void* object)
            {
                const auto& reference = *static_cast<const AssetReference*>(object);
                return Ant::Reflection::PropertyAccessResult::Success(
                    Ant::Reflection::PropertyValue::FromString(reference.GetPath()));
            },
            [](void* object, const Ant::Reflection::PropertyValue& value)
            {
                auto& reference = *static_cast<AssetReference*>(object);
                Ant::Result<AssetReference, std::string> parsed =
                    AssetReference::Parse(value.AsString());
                if (!parsed.HasValue())
                {
                    return Ant::Reflection::PropertyAccessResult::Failure(
                        parsed.GetError());
                }
                reference = std::move(parsed.GetValue());
                return Ant::Reflection::PropertyAccessResult::Success();
            },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Path",
                .m_Category = "Asset",
            }));
        result = MergeRegistration(result, registry.RegisterType(std::move(assetReferenceType)));

        Ant::Reflection::TypeInfo materialType(
            Ant::Reflection::TypeId::For<MaterialAsset>(),
            "MaterialAsset",
            "Asset",
            sizeof(MaterialAsset));
        materialType.AddProperty(Ant::Reflection::PropertyInfo::CreateReadOnly<MaterialAsset, Ant::Math::LinearColor>(
            "BaseColor",
            Ant::Reflection::PropertyValueType::LinearColor,
            Ant::Reflection::PropertyFlags::Serializable | Ant::Reflection::PropertyFlags::ReadOnly,
            Ant::Reflection::PropertyTransactionPolicy::NotTransactional,
            [](const MaterialAsset& material) { return material.GetBaseColor(); },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Base Color",
                .m_Category = "Material",
            }));
        using Ant::Reflection::PropertyFlags;
        using Ant::Reflection::PropertyInfo;
        using Ant::Reflection::PropertyTransactionPolicy;
        using Ant::Reflection::PropertyValueType;
        constexpr auto savedReadOnly = PropertyFlags::Serializable | PropertyFlags::ReadOnly;
        const auto addSurfaceScalar = [&](const char* name, auto field, double maximum, double minimum = 0.0)
        {
            materialType.AddProperty(PropertyInfo::CreateReadOnly<MaterialAsset, float>(
                name, PropertyValueType::Float, savedReadOnly, PropertyTransactionPolicy::NotTransactional,
                [field](const MaterialAsset& asset) { return asset.GetSurfaceParameters().*field; },
                {.m_DisplayName = name, .m_Category = "Material", .m_MinValue = minimum, .m_MaxValue = maximum}));
        };
        addSurfaceScalar("Metallic", &MaterialSurfaceParameters::m_Metallic, 1.0);
        addSurfaceScalar("Roughness", &MaterialSurfaceParameters::m_Roughness, 1.0);
        addSurfaceScalar("SpecularFactor", &MaterialSurfaceParameters::m_SpecularFactor, 1.0);
        addSurfaceScalar("ClearcoatFactor", &MaterialSurfaceParameters::m_ClearcoatFactor, 1.0);
        addSurfaceScalar("ClearcoatRoughness", &MaterialSurfaceParameters::m_ClearcoatRoughness, 1.0);
        addSurfaceScalar("DiffuseWrap", &MaterialSurfaceParameters::m_DiffuseWrap, 1.0);
        addSurfaceScalar("FabricSheen", &MaterialSurfaceParameters::m_FabricSheen, 1.0);
        addSurfaceScalar("FiberAnisotropy", &MaterialSurfaceParameters::m_FiberAnisotropy, 1.0);
        addSurfaceScalar("IrisDepth", &MaterialSurfaceParameters::m_IrisDepth, 1.0);
        addSurfaceScalar("GlassThickness", &MaterialSurfaceParameters::m_GlassThickness, 1.0);
        addSurfaceScalar("GlassIor", &MaterialSurfaceParameters::m_GlassIor, 2.5, 1.0);
        addSurfaceScalar("SurfaceRipple", &MaterialSurfaceParameters::m_SurfaceRipple, 1.0);
        addSurfaceScalar("VaporDensity", &MaterialSurfaceParameters::m_VaporDensity, 1.0);
        addSurfaceScalar("PortraitResponse", &MaterialSurfaceParameters::m_PortraitResponse, 1.0);
        materialType.AddProperty(PropertyInfo::CreateReadOnly<MaterialAsset, Ant::Math::LinearColor>(
            "SpecularColor", PropertyValueType::LinearColor, savedReadOnly, PropertyTransactionPolicy::NotTransactional,
            [](const MaterialAsset& asset) { return asset.GetSurfaceParameters().m_SpecularColor; },
            {.m_DisplayName = "Specular Color", .m_Category = "Material", .m_MinValue = 0.0}));
        materialType.AddProperty(PropertyInfo::CreateReadOnly<MaterialAsset, bool>(
            "AlphaMasked", PropertyValueType::Bool, savedReadOnly, PropertyTransactionPolicy::NotTransactional,
            [](const MaterialAsset& asset) { return asset.GetSurfaceParameters().m_bAlphaMasked; },
            {.m_DisplayName = "Alpha Masked", .m_Category = "Material"}));
        materialType.AddProperty(PropertyInfo::CreateReadOnly<MaterialAsset, float>(
            "AlphaCutoff", PropertyValueType::Float, savedReadOnly, PropertyTransactionPolicy::NotTransactional,
            [](const MaterialAsset& asset) { return asset.GetSurfaceParameters().m_AlphaCutoff; },
            {.m_DisplayName = "Alpha Cutoff", .m_Category = "Material", .m_MinValue = 0.0}));
        materialType.AddProperty(PropertyInfo::CreateReadOnly<MaterialAsset, bool>(
            "DoubleSided", PropertyValueType::Bool, savedReadOnly, PropertyTransactionPolicy::NotTransactional,
            [](const MaterialAsset& asset) { return asset.GetSurfaceParameters().m_bDoubleSided; },
            {.m_DisplayName = "Double Sided", .m_Category = "Material"}));
        materialType.AddProperty(PropertyInfo::CreateReadOnly<MaterialAsset, bool>(
            "ThinGlass", PropertyValueType::Bool, savedReadOnly, PropertyTransactionPolicy::NotTransactional,
            [](const MaterialAsset& asset) { return asset.GetSurfaceParameters().m_bThinGlass; },
            {.m_DisplayName = "Thin Glass", .m_Category = "Material"}));
        materialType.AddProperty(PropertyInfo::CreateReadOnly<MaterialAsset, float>(
            "NormalScale", PropertyValueType::Float, savedReadOnly, PropertyTransactionPolicy::NotTransactional,
            [](const MaterialAsset& asset) { return asset.GetSurfaceParameters().m_NormalScale; },
            {.m_DisplayName = "Normal Scale", .m_Category = "Material", .m_MinValue = 0.0}));
        materialType.AddProperty(PropertyInfo::CreateReadOnly<MaterialAsset, Ant::Math::LinearColor>(
            "Emissive", PropertyValueType::LinearColor, savedReadOnly, PropertyTransactionPolicy::NotTransactional,
            [](const MaterialAsset& asset) { return asset.GetSurfaceParameters().m_Emissive; },
            {.m_DisplayName = "Emissive", .m_Category = "Material"}));
        const auto addTextureSlot = [&](const char* name, MaterialTextureSlot slot)
        {
            materialType.AddProperty(PropertyInfo::CreateReadOnly<MaterialAsset, Ant::Reflection::AssetReferenceValue>(
                name, PropertyValueType::AssetReference, savedReadOnly, PropertyTransactionPolicy::NotTransactional,
                [slot](const MaterialAsset& asset)
                {
                    const auto& reference = asset.GetTextureReference(slot);
                    return Ant::Reflection::AssetReferenceValue{
                        reference.IsValid() ? reference.ToSerializedString() : std::string{}};
                },
                {.m_DisplayName = name, .m_Category = "Material"}));
        };
        addTextureSlot("AlbedoTexture", MaterialTextureSlot::Albedo);
        addTextureSlot("NormalTexture", MaterialTextureSlot::Normal);
        addTextureSlot("OrmTexture", MaterialTextureSlot::Orm);
        materialType.AddProperty(Ant::Reflection::PropertyInfo::CreateReadOnly<MaterialAsset, std::string>(
            "DebugName",
            Ant::Reflection::PropertyValueType::String,
            Ant::Reflection::PropertyFlags::Serializable | Ant::Reflection::PropertyFlags::ReadOnly,
            Ant::Reflection::PropertyTransactionPolicy::NotTransactional,
            [](const MaterialAsset& material) { return material.GetDebugName(); },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Debug Name",
                .m_Category = "Asset",
            }));
        result = MergeRegistration(result, registry.RegisterType(std::move(materialType)));

        Ant::Reflection::TypeInfo textureType(
            Ant::Reflection::TypeId::For<TextureAsset>(),
            "TextureAsset",
            "Asset",
            sizeof(TextureAsset));
        textureType.AddProperty(Ant::Reflection::PropertyInfo::CreateReadOnly<TextureAsset, std::uint64_t>(
            "Width",
            Ant::Reflection::PropertyValueType::UInt64,
            Ant::Reflection::PropertyFlags::Serializable | Ant::Reflection::PropertyFlags::ReadOnly,
            Ant::Reflection::PropertyTransactionPolicy::NotTransactional,
            [](const TextureAsset& texture) { return static_cast<std::uint64_t>(texture.GetWidth()); },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Width",
                .m_Category = "Texture",
            }));
        textureType.AddProperty(Ant::Reflection::PropertyInfo::CreateReadOnly<TextureAsset, std::uint64_t>(
            "Height",
            Ant::Reflection::PropertyValueType::UInt64,
            Ant::Reflection::PropertyFlags::Serializable | Ant::Reflection::PropertyFlags::ReadOnly,
            Ant::Reflection::PropertyTransactionPolicy::NotTransactional,
            [](const TextureAsset& texture) { return static_cast<std::uint64_t>(texture.GetHeight()); },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Height",
                .m_Category = "Texture",
            }));
        result = MergeRegistration(result, registry.RegisterType(std::move(textureType)));

        Ant::Reflection::TypeInfo meshType(
            Ant::Reflection::TypeId::For<StaticMeshAsset>(),
            "StaticMeshAsset",
            "Asset",
            sizeof(StaticMeshAsset));
        meshType.AddProperty(Ant::Reflection::PropertyInfo::CreateReadOnly<StaticMeshAsset, std::uint64_t>(
            "VertexCount",
            Ant::Reflection::PropertyValueType::UInt64,
            Ant::Reflection::PropertyFlags::Serializable | Ant::Reflection::PropertyFlags::ReadOnly,
            Ant::Reflection::PropertyTransactionPolicy::NotTransactional,
            [](const StaticMeshAsset& mesh) { return static_cast<std::uint64_t>(mesh.GetVertexCount()); },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Vertex Count",
                .m_Category = "Mesh",
            }));
        meshType.AddProperty(Ant::Reflection::PropertyInfo::CreateReadOnly<StaticMeshAsset, std::uint64_t>(
            "IndexCount",
            Ant::Reflection::PropertyValueType::UInt64,
            Ant::Reflection::PropertyFlags::Serializable | Ant::Reflection::PropertyFlags::ReadOnly,
            Ant::Reflection::PropertyTransactionPolicy::NotTransactional,
            [](const StaticMeshAsset& mesh) { return static_cast<std::uint64_t>(mesh.GetIndexCount()); },
            Ant::Reflection::PropertyEditorMetadata{
                .m_DisplayName = "Index Count",
                .m_Category = "Mesh",
            }));
        result = MergeRegistration(result, registry.RegisterType(std::move(meshType)));

        return result;
    }
}
