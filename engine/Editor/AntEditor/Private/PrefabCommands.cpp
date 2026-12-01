#include "EditorSceneDocumentImpl.h"

#include "AssetImporter.h"
#include "ProjectPaths.h"

#include <map>
#include <system_error>
#include <unordered_map>

namespace Ant::Editor
{
    namespace
    {
        using Ant::Scene::SceneObjectId;
        using namespace Ant::Asset;
        using namespace Ant::Serialization;
        using namespace Ant::IO;
        namespace fs = std::filesystem;

        struct PrefabSource
        {
            AssetData m_Asset;
            PrefabDocument m_Prefab;
            std::string m_Bytes;
        };

        using SourceResult = Ant::Result<PrefabSource, std::string>;

        SourceResult ReadPrefab(const AssetRegistry& registry, const AssetReference& reference,
                                SceneValidationServices services)
        {
            if (!reference.IsValid() ||
                (reference.GetTypeHint() != AssetType::Unknown && reference.GetTypeHint() != AssetType::Prefab))
                return SourceResult::Failure("expected a prefab asset reference");
            const auto* data = reference.IsPersistent() ? registry.FindById(reference.GetId()) :
                registry.FindByPath(reference.GetAssetPath());
            if (!data || data->m_Type != AssetType::Prefab || !data->m_Id.IsPersistent())
            {
                const auto* byPath = registry.FindByPath(reference.GetAssetPath());
                if (byPath && !byPath->m_SourceContentError.empty())
                    return SourceResult::Failure(byPath->m_SourceContentError);
                return SourceResult::Failure("prefab asset was not found: " + reference.ToSerializedString());
            }
            auto bytes = ReadAssetSourceFile(data->m_SourceFile);
            if (!bytes)
                return SourceResult::Failure(std::move(bytes.GetError()));
            auto document = ParsePrefabDocument(bytes.GetValue(), services, data->m_SourceFile.string());
            if (!document)
                return SourceResult::Failure(std::move(document.GetError()));
            if (!data->m_bHasPersistentMetadata &&
                AssetId::Persistent(document.GetValue().m_Template.m_SceneId).GetValue() != data->m_Id)
                return SourceResult::Failure("embedded prefab asset identity changed: " + data->m_SourceFile.string());
            return SourceResult::Success(PrefabSource{
                *data, std::move(document.GetValue()), std::move(bytes.GetValue())});
        }

        AtomicFilePrepareResult PreparePrefabWrite(const fs::path& path, std::string_view bytes,
                                                    SceneValidationServices services, bool install)
        {
            AtomicFileRequest request;
            request.m_TargetPath = path;
            request.m_Content = bytes;
            request.m_Operation = install ? AtomicFileOperation::InstallIfAbsent : AtomicFileOperation::ReplaceExisting;
            request.m_Validator = [bytes, services](std::string_view readback) {
                if (bytes != readback)
                    return Ant::Status::Failure("prefab readback differs from the validated asset");
                auto parsed = ParsePrefabDocument(readback, services);
                return parsed ? Ant::Status::Success() : Ant::Status::Failure(parsed.GetError());
            };
            return AtomicFileWriter::Prepare(request);
        }

        AssetReference CanonicalReference(const AssetData& data)
        {
            return AssetReference::FromIdAndPath(data.m_Id, data.m_Path, AssetType::Prefab);
        }
    }

    Ant::Status EditorSceneDocument::Impl::ValidatePrefabAssets(
        const Document& document, const PrefabChange* updated, bool undo) const
    {
        if (document.m_PrefabInstances.empty())
            return Ant::Status::Success();
        std::unordered_map<Id, const SceneActorRecord*> actors;
        actors.reserve(document.m_Actors.size());
        for (const auto& actor : document.m_Actors)
            actors.emplace(actor.m_Id, &actor);
        std::map<AssetId, PrefabDocument> validated;
        if (updated)
        {
            const auto& bytes = undo ? *updated->m_Before : updated->m_After;
            auto parsed = ParsePrefabDocument(bytes, Services(), updated->m_Path.string());
            if (!parsed)
                return Ant::Status::Failure(parsed.GetError());
            validated.emplace(updated->m_Asset.GetId(), std::move(parsed.GetValue()));
        }
        for (const auto& instance : document.m_PrefabInstances)
        {
            const auto& id = instance.m_Asset.GetId();
            auto found = validated.find(id);
            if (found == validated.end())
            {
                auto source = ReadPrefab(m_Context.GetAssetRegistry(), instance.m_Asset, Services());
                if (!source)
                    return Ant::Status::Failure(source.GetError());
                found = validated.emplace(id, std::move(source.GetValue().m_Prefab)).first;
            }
            const auto actor = actors.find(instance.m_Actor);
            if (actor == actors.end())
                return Ant::Status::Failure("expanded prefab actor was not found: " + instance.m_Actor.ToString());
            auto mapping = ValidatePrefabMapping(*actor->second, instance, found->second);
            if (!mapping)
                return mapping;
        }
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::Impl::TrackPrefabProperty(Document& scene, Id id,
                                                               std::string_view name) const
    {
        auto* instance = FindPrefabInstance(scene, id);
        if (!instance)
            return Ant::Status::Success();
        auto source = ReadPrefab(m_Context.GetAssetRegistry(), instance->m_Asset, Services());
        if (!source)
            return Ant::Status::Failure(source.GetError());
        return ReconcilePrefabOverride(scene, *instance, source.GetValue().m_Prefab, id, name);
    }

    Ant::Status EditorSceneDocument::Impl::WritePrefabChange(const PrefabChange& change, bool undo) const
    {
        if (!change.m_Before)
        {
            auto observed = ReadAssetSourceFile(change.m_Path);
            return observed && observed.GetValue() == change.m_After
                ? Ant::Status::Success()
                : Ant::Status::Failure("prefab changed on disk during refresh: " + change.m_Path.string());
        }
        const std::string& expected = undo ? change.m_After : *change.m_Before;
        const std::string& next = undo ? *change.m_Before : change.m_After;
        auto disk = PreparePrefabWrite(change.m_Path, next, Services(), false);
        if (!disk)
            return Ant::Status::Failure(disk.GetError().m_Reason);
        if (disk.GetValue().GetEvidence().m_Baseline.m_Content != AtomicFileWriter::ComputeFingerprint(expected))
            return Ant::Status::Failure("prefab changed on disk since this edit: " + change.m_Path.string());
        auto committed = AtomicFileWriter::Commit(std::move(disk.GetValue()));
        if (!committed.m_Result.IsCommitted())
            return Ant::Status::Failure(committed.m_Result.m_Reason + " (" + change.m_Path.string() + ")");
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::CreatePrefab(const fs::path& path, SceneObjectId actor)
    {
        if (IsTransactionActive())
            return Ant::Status::Failure("finish the scene transaction before creating a prefab asset");
        const auto synced = m_Impl->SyncExternalChanges();
        if (!synced)
            return synced;
        const auto& project = m_Impl->m_Context.GetProjectContext();
        if (project.GetProjectFile().empty() || InferAssetTypeFromExtension(path) != AssetType::Prefab)
            return Ant::Status::Failure("choose a .antprefab path within the project's content roots");
        const auto target = Ant::Project::NormalizeProjectPath(path.is_absolute() ? path : project.GetProjectRoot() / path);
        const auto logical = project.MakeAssetPath(target);
        if (!logical.IsValid())
            return Ant::Status::Failure(logical.GetErrorMessage());
        auto& registry = m_Impl->m_Context.GetAssetRegistry();
        if (registry.FindByPath(logical.m_Path))
            return Ant::Status::Failure("a prefab already exists at " + logical.m_Path.ToString());
        auto metadataPath = target;
        metadataPath.replace_extension(".antmeta");
        std::error_code error;
        if (fs::exists(metadataPath, error))
            return Ant::Status::Failure("prefab destination already has an asset metadata file");
        if (error)
            return Ant::Status::Failure(error.message());

        auto prefab = MakePrefabDocument(*m_Impl->m_Snapshot, actor);
        if (!prefab)
            return Ant::Status::Failure(prefab.GetError());
        const auto services = m_Impl->Services();
        auto encoded = WritePrefabDocument(prefab.GetValue(), services);
        if (!encoded)
            return Ant::Status::Failure(encoded.GetError());

        AssetData asset;
        asset.m_Path = logical.m_Path;
        asset.m_Id = AssetId::Persistent(prefab.GetValue().m_Template.m_SceneId).GetValue();
        asset.m_Type = AssetType::Prefab;
        asset.m_SourceFile = target;
        asset.m_DisplayName = target.stem().string();
        auto disk = PreparePrefabWrite(target, encoded.GetValue(), services, true);
        if (!disk)
            return Ant::Status::Failure(disk.GetError().m_Reason);
        auto candidate = registry.PrepareAdditivePublication(std::move(asset), SceneBytes(encoded.GetValue()));
        if (!candidate)
            return Ant::Status::Failure("could not register the new prefab");
        auto& manager = m_Impl->m_Context.GetAssetManager();
        auto rebind = manager.PrepareCompatibleRebind(candidate.GetValue());
        if (!rebind)
            return Ant::Status::Failure(rebind.GetError().m_Message);
        auto permit = manager.AcquirePreparedRebindCommitPermit(
            registry, std::move(candidate.GetValue()), std::move(rebind.GetValue()));
        if (!permit.IsValid())
            return Ant::Status::Failure("project assets changed while preparing the prefab");
        auto committed = AtomicFileWriter::Commit(std::move(disk.GetValue()));
        if (!committed.m_Result.IsCommitted())
            return Ant::Status::Failure(committed.m_Result.m_Reason);
        permit.m_Permit.PublishWithoutLedgerReplacementAtCommitHook();
        permit.m_Permit.CompleteAfterActivation();
        manager.DrainDeferredRetiredReleases();
        m_Impl->m_Context.GetAssetBrowserModel().RefreshFromRegistry();
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::PlacePrefab(const AssetReference& asset)
    {
        auto source = ReadPrefab(m_Impl->m_Context.GetAssetRegistry(), asset, m_Impl->Services());
        if (!source)
            return Ant::Status::Failure(source.GetError());
        return m_Impl->Apply([&](auto& doc, auto& selection) {
            auto placed = Ant::Serialization::PlacePrefab(doc, source.GetValue().m_Prefab,
                                                          CanonicalReference(source.GetValue().m_Asset));
            if (!placed)
                return Ant::Status::Failure(placed.GetError());
            selection = placed.GetValue();
            return Ant::Status::Success();
        });
    }

    std::optional<PrefabInstance> EditorSceneDocument::GetPrefabInstance(SceneObjectId target) const
    {
        if (m_Impl->m_Snapshot)
            if (const auto* instance = FindPrefabInstance(*m_Impl->m_Snapshot, target))
                return *instance;
        return std::nullopt;
    }

    Ant::Status EditorSceneDocument::RefreshPrefab(SceneObjectId target)
    {
        return m_Impl->RefreshInstance(target, std::nullopt);
    }

    Ant::Status EditorSceneDocument::Impl::RefreshInstance(Id target, std::optional<std::string_view> revert)
    {
        const auto synced = SyncExternalChanges();
        if (!synced)
            return synced;
        const auto* current = FindPrefabInstance(*m_Snapshot, target);
        if (!current)
            return Ant::Status::Failure("target is not a prefab instance");
        auto source = ReadPrefab(m_Context.GetAssetRegistry(), current->m_Asset, Services());
        if (!source)
            return Ant::Status::Failure(source.GetError());
        auto& asset = source.GetValue();
        return Apply([&](auto& doc, auto&) {
            auto* instance = FindPrefabInstance(doc, target);
            if (!instance)
                return Ant::Status::Failure("target is not a prefab instance");
            if (revert)
            {
                const PrefabOverride key{FindTemplateObject(*instance, target), std::string(*revert)};
                if (!instance->m_Overrides.erase(key))
                    return Ant::Status::Failure("target property has no prefab override");
            }
            return Ant::Serialization::RefreshPrefab(doc, *instance, asset.m_Prefab);
        }, {}, PrefabChange{CanonicalReference(asset.m_Asset), asset.m_Asset.m_SourceFile, std::nullopt,
                            std::move(asset.m_Bytes)});
    }

    Ant::Status EditorSceneDocument::ApplyPrefabOverride(SceneObjectId target, std::string_view name)
    {
        if (IsTransactionActive())
            return Ant::Status::Failure("finish the scene transaction before changing a prefab asset");
        const auto synced = m_Impl->SyncExternalChanges();
        if (!synced)
            return synced;
        const auto* instance = FindPrefabInstance(*m_Impl->m_Snapshot, target);
        if (!instance)
            return Ant::Status::Failure("target is not a prefab instance");
        const PrefabOverride key{FindTemplateObject(*instance, target), std::string(name)};
        if (!instance->m_Overrides.contains(key))
            return Ant::Status::Failure("target property has no prefab override");
        const auto instanceActor = instance->m_Actor;
        const auto asset = instance->m_Asset.GetId();
        auto source = ReadPrefab(m_Impl->m_Context.GetAssetRegistry(), instance->m_Asset, m_Impl->Services());
        if (!source)
            return Ant::Status::Failure(source.GetError());
        auto& assetData = source.GetValue();
        auto checked = ValidatePrefabMapping(*m_Impl->m_Snapshot, *instance, assetData.m_Prefab);
        if (!checked)
            return checked;
        const auto promoted = PromotePrefabOverride(*m_Impl->m_Snapshot, *instance, assetData.m_Prefab, key);
        if (!promoted)
            return promoted;
        auto encoded = WritePrefabDocument(assetData.m_Prefab, m_Impl->Services());
        if (!encoded)
            return Ant::Status::Failure(encoded.GetError());
        return m_Impl->Apply([&](auto& doc, auto&) {
            auto* applied = FindPrefabInstance(doc, instanceActor);
            if (!applied || !applied->m_Overrides.erase(key))
                return Ant::Status::Failure("target property has no prefab override");
            return RefreshPrefabInstances(doc, asset, assetData.m_Prefab);
        }, {}, Impl::PrefabChange{CanonicalReference(assetData.m_Asset), assetData.m_Asset.m_SourceFile, std::move(assetData.m_Bytes),
                                   std::move(encoded.GetValue())});
    }

    Ant::Status EditorSceneDocument::RevertPrefabOverride(SceneObjectId target, std::string_view name)
    {
        return m_Impl->RefreshInstance(target, name);
    }
}
