#include "SceneAssetServices.h"

#include "AssetSerializer.h"
#include "MaterialAsset.h"
#include "PrefabDocument.h"

#include <algorithm>
#include <new>
#include <set>
#include <utility>

namespace Ant::Serialization
{
    namespace
    {
        std::string ErrorMessage(const SerializationDiagnostics& diagnostics, const char* fallback)
        {
            for (const SerializationDiagnostic& record : diagnostics.GetRecords())
            {
                if (record.m_Severity == SerializationDiagnosticSeverity::Error)
                {
                    std::string location;
                    if (record.m_Line != 0)
                    {
                        location = "line " + std::to_string(record.m_Line) + ", column " +
                            std::to_string(record.m_Column) + ": ";
                    }
                    if (!record.m_FieldPath.empty())
                    {
                        location += record.m_FieldPath + ": ";
                    }
                    return location + record.m_Message;
                }
            }
            return fallback;
        }

        Ant::Asset::AssetImportResult ImportMaterial(const Ant::Asset::AssetImportRequest& request)
        {
            auto content = request.ReadText();
            if (!content.HasValue())
            {
                return { .m_ErrorMessage = std::move(content.GetError()) };
            }
            auto material = AssetSerializer::LoadMaterial(
                content.GetValue(), request.m_Data.m_SourceFile.string());
            if (material.m_Diagnostics.HasErrors())
            {
                return { .m_ErrorMessage = ErrorMessage(material.m_Diagnostics, "invalid material document") };
            }
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::Material;
            loaded.m_Material = Ant::MakeShared<Ant::Asset::MaterialAsset>(
                material.m_Document.m_BaseColor,
                std::move(material.m_Document.m_AlbedoTexture),
                Ant::Asset::AssetHandle{},
                std::move(material.m_Document.m_DebugName),
                material.m_Document.m_Surface,
                std::move(material.m_Document.m_NormalTexture),
                std::move(material.m_Document.m_OrmTexture),
                std::move(material.m_Document.m_Parent), material.m_Document.m_Overrides);
            return { .m_bSuccess = true, .m_LoadedAsset = std::move(loaded) };
        }

        class MaterialDependencyExtractor final : public Ant::Asset::IAssetDependencyExtractor
        {
        public:
            Ant::Asset::AssetType GetAssetType() const noexcept override
            {
                return Ant::Asset::AssetType::Material;
            }

            Ant::Asset::AssetDependencyExtractionResult ExtractDependencies(
                const Ant::Asset::AssetDependencyExtractionRequest& request) const override
            {
                using Result = Ant::Asset::AssetDependencyExtractionResult;
                const auto bytes = request.m_AuthoritativeContent;
                auto material = AssetSerializer::LoadMaterial(
                    bytes.empty() ? std::string{} :
                        std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()),
                    request.m_AssetData.m_SourceFile.string());
                if (bytes.empty() || material.m_Diagnostics.HasErrors())
                {
                    return Result::Failure({
                        .m_Code = Ant::Asset::AssetDependencyExtractionErrorCode::InvalidSourceFile,
                        .m_Message = ErrorMessage(material.m_Diagnostics, "invalid material document"),
                    });
                }

                std::vector<Ant::Asset::AssetReference> dependencies;
                if (const auto& parent = material.m_Document.m_Parent; parent.IsValid())
                    dependencies.push_back(Ant::Asset::AssetReference::FromIdAndPath(
                        parent.GetId(), parent.GetAssetPath(), Ant::Asset::AssetType::Material));
                for (const auto* slot : {&material.m_Document.m_AlbedoTexture,
                    &material.m_Document.m_NormalTexture, &material.m_Document.m_OrmTexture})
                {
                    if (slot->IsValid() && std::ranges::find(dependencies, *slot) == dependencies.end())
                    {
                        dependencies.push_back(*slot);
                    }
                }
                return Result::Success(std::move(dependencies));
            }
        };

        Ant::Asset::AssetImportResult ImportScene(
            const Ant::Asset::AssetImportRequest& request,
            SceneValidationServices services)
        {
            std::string fileContent;
            std::span<const std::byte> bytes = request.m_AuthoritativeContent;
            if (!request.m_bHasAuthoritativeContent)
            {
                auto content = request.ReadText();
                if (!content.HasValue())
                {
                    return { .m_ErrorMessage = std::move(content.GetError()) };
                }
                fileContent = std::move(content.GetValue());
                bytes = std::as_bytes(std::span(fileContent));
            }
            auto prepared = PrepareSceneAssetDocument(
                bytes, request.m_Data.m_Id, services, request.m_Data.m_SourceFile.string());
            if (!prepared.HasValue())
            {
                return { .m_ErrorMessage = ErrorMessage(prepared.GetError().m_Diagnostics, "invalid scene document") };
            }
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::Scene;
            loaded.m_SceneDocument = prepared.GetValue().GetDocumentSnapshot();
            return { .m_bSuccess = true, .m_LoadedAsset = std::move(loaded) };
        }

        Ant::Asset::AssetImportResult ImportPrefab(
            const Ant::Asset::AssetImportRequest& request, SceneValidationServices services)
        {
            auto bytes = request.ReadText();
            if (!bytes)
                return { .m_ErrorMessage = std::move(bytes.GetError()) };
            auto prefab = ParsePrefabDocument(bytes.GetValue(), services, request.m_Data.m_SourceFile.string());
            if (!prefab)
                return { .m_ErrorMessage = std::move(prefab.GetError()) };
            if (!request.m_Data.m_bHasPersistentMetadata &&
                Ant::Asset::AssetId::Persistent(prefab.GetValue().m_Template.m_SceneId).GetValue() != request.m_Data.m_Id)
                return { .m_ErrorMessage = "embedded prefab asset identity changed" };
            Ant::Asset::LoadedAsset loaded;
            loaded.m_Data = request.m_Data;
            loaded.m_Type = Ant::Asset::AssetType::Prefab;
            loaded.m_PrefabDocument = Ant::MakeShared<PrefabDocument>(std::move(prefab.GetValue()));
            return { .m_bSuccess = true, .m_LoadedAsset = std::move(loaded) };
        }

        class SceneDependencyExtractor final : public Ant::Asset::IAssetDependencyExtractor
        {
        public:
            SceneDependencyExtractor(SceneValidationServices services, Ant::Asset::AssetType type) noexcept
                : m_Services(services), m_Type(type)
            {
            }

            Ant::Asset::AssetType GetAssetType() const noexcept override
            {
                return m_Type;
            }

            Ant::Asset::AssetDependencyExtractionResult ExtractDependencies(
                const Ant::Asset::AssetDependencyExtractionRequest& request) const override
            {
                using Result = Ant::Asset::AssetDependencyExtractionResult;
                auto description = DescribeContent(request);
                if (!description.HasValue())
                {
                    return Result::Failure(std::move(description.GetError()));
                }
                return Result::Success(std::move(description.GetValue().m_Dependencies));
            }

            Ant::Asset::AssetContentDescriptionResult DescribeContent(
                const Ant::Asset::AssetDependencyExtractionRequest& request) const override
            {
                using Result = Ant::Asset::AssetContentDescriptionResult;
                using Code = Ant::Asset::AssetDependencyExtractionErrorCode;
                if (!m_Services.IsValid())
                {
                    return Result::Failure({ .m_Code = Code::InvalidContent,
                        .m_Message = "scene extraction requires a matching frozen registry and actor catalog" });
                }
                if (m_Type == Ant::Asset::AssetType::Prefab)
                {
                    auto text = std::string_view(reinterpret_cast<const char*>(request.m_AuthoritativeContent.data()),
                        request.m_AuthoritativeContent.size());
                    auto prefab = ParsePrefabDocument(text, m_Services, request.m_AssetData.m_SourceFile.string());
                    if (!prefab)
                        return Result::Failure({ .m_Code = Code::InvalidSourceFile,
                            .m_Message = std::move(prefab.GetError()) });
                    return DescribeDocument(prefab.GetValue().m_Template);
                }
                auto prepared = PrepareSceneAssetDocument(request.m_AuthoritativeContent,
                    request.m_AssetData.m_Id, m_Services, request.m_AssetData.m_SourceFile.string());
                if (!prepared.HasValue())
                {
                    const auto& failure = prepared.GetError();
                    const auto& diagnostics = failure.m_Diagnostics;
                    const bool allocationFailure = failure.m_Status == SceneOperationStatus::AllocationFailed ||
                        diagnostics.GetDroppedDiagnosticCount() != 0;
                    const bool callbackFailure = std::ranges::any_of(diagnostics.GetRecords(), [](const auto& diagnostic)
                    {
                        return diagnostic.m_Code == SerializationDiagnosticCode::FactoryFailed;
                    });
                    Code code = Code::InvalidSourceFile;
                    if (allocationFailure)
                    {
                        code = Code::AllocationFailed;
                    }
                    else if (callbackFailure)
                    {
                        code = Code::ExtractorException;
                    }
                    return Result::Failure({
                        .m_Code = code,
                        .m_Message = ErrorMessage(diagnostics, "invalid scene document"),
                    });
                }

                return DescribeDocument(prepared.GetValue().GetDocument());
            }

        private:
            static Ant::Asset::AssetContentDescriptionResult DescribeDocument(const SceneDocument& document)
            {
                using Result = Ant::Asset::AssetContentDescriptionResult;
                using Code = Ant::Asset::AssetDependencyExtractionErrorCode;
                std::vector<Ant::Asset::AssetReference> dependencies;
                std::set<std::string> seen;
                const auto collect = [&](const std::vector<ScenePropertyRecord>& properties)
                {
                    for (const ScenePropertyRecord& property : properties)
                    {
                        if (property.m_DeclaredType != Ant::Reflection::PropertyValueType::AssetReference)
                        {
                            continue;
                        }
                        const auto& text = property.m_Value.AsAssetReference().m_Path;
                        if (!text.empty() && seen.insert(text).second)
                        {
                            auto reference = Ant::Asset::AssetReference::Parse(text);
                            if (!reference.HasValue() || !reference.GetValue().IsValid())
                            {
                                return false;
                            }
                            dependencies.push_back(std::move(reference.GetValue()));
                        }
                    }
                    return true;
                };
                for (const SceneActorRecord& actor : document.m_Actors)
                {
                    if (!collect(actor.m_Properties) ||
                        !std::all_of(actor.m_Components.begin(), actor.m_Components.end(),
                            [&](const SceneComponentRecord& component) { return collect(component.m_Properties); }))
                    {
                        return Result::Failure({ .m_Code = Code::InvalidContent,
                            .m_Message = "invalid serialized asset reference on Actor " + actor.m_Id.ToString() });
                    }
                }
                for (const auto& instance : document.m_PrefabInstances)
                {
                    if (seen.insert(instance.m_Asset.ToSerializedString()).second)
                        dependencies.push_back(instance.m_Asset);
                }
                return Result::Success({
                    .m_Dependencies = std::move(dependencies),
                    .m_EmbeddedId = document.m_bMigratedFromLegacy ? Ant::Asset::AssetId{}
                        : Ant::Asset::AssetId::Persistent(document.m_SceneId).GetValue(),
                });
            }

            SceneValidationServices m_Services;
            Ant::Asset::AssetType m_Type;
        };
    }

    Ant::Asset::AssetImporter CreateRuntimeAssetImporter(SceneValidationServices services)
    {
        Ant::Asset::AssetImporter importer = Ant::Asset::AssetImporter::CreateDefault();
        importer.Register(Ant::Asset::AssetType::Material, ".antmat", ImportMaterial);
        importer.Register(Ant::Asset::AssetType::Scene, ".antscene",
            [services](const Ant::Asset::AssetImportRequest& request) { return ImportScene(request, services); });
        importer.Register(Ant::Asset::AssetType::Prefab, ".antprefab",
            [services](const Ant::Asset::AssetImportRequest& request) { return ImportPrefab(request, services); });
        return importer;
    }

    Ant::Asset::AssetDependencyExtractorRegistrationResult RegisterSceneDependencyExtractor(
        Ant::Asset::AssetRegistry& registry, SceneValidationServices services)
    {
        try
        {
            using Ant::Asset::AssetType;
            auto scene = registry.RegisterDependencyExtractor(AssetType::Scene,
                Ant::MakeShared<SceneDependencyExtractor>(services, AssetType::Scene));
            if (!scene.IsRegistered())
                return scene;
            return registry.RegisterDependencyExtractor(AssetType::Prefab,
                Ant::MakeShared<SceneDependencyExtractor>(services, AssetType::Prefab));
        }
        catch (const std::bad_alloc&)
        {
            return { .m_Status = Ant::Asset::AssetDependencyExtractorRegistrationStatus::AllocationFailed,
                .m_Message = "could not allocate scene dependency extractor" };
        }
    }

    Ant::Asset::AssetDependencyExtractorRegistrationResult RegisterMaterialDependencyExtractor(
        Ant::Asset::AssetRegistry& registry)
    {
        try
        {
            return registry.RegisterDependencyExtractor(Ant::Asset::AssetType::Material,
                Ant::MakeShared<MaterialDependencyExtractor>());
        }
        catch (const std::bad_alloc&)
        {
            return { .m_Status = Ant::Asset::AssetDependencyExtractorRegistrationStatus::AllocationFailed,
                .m_Message = "could not allocate material dependency extractor" };
        }
    }

    SceneDocumentPreparationResult PrepareSceneAssetDocument(
        std::span<const std::byte> bytes,
        const Ant::Asset::AssetId& assetId,
        SceneValidationServices services,
        std::string sourceName)
    {
        auto parsed = ParseSceneInput(bytes, std::move(sourceName));
        if (!parsed.HasValue())
        {
            return SceneDocumentPreparationResult::Failure(std::move(parsed.GetError()));
        }
        const SceneMigrationContext context{ assetId, parsed.GetValue().GetSourceVersion() };
        auto draft = MigrateSceneInputToV2(std::move(parsed.GetValue()),
            assetId.IsPersistent() ? &context : nullptr, services);
        if (!draft.HasValue())
        {
            return SceneDocumentPreparationResult::Failure(std::move(draft.GetError()));
        }
        return ValidateSceneDocument(std::move(draft.GetValue()), services);
    }
}
