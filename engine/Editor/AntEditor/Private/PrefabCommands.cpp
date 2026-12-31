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

    Ant::Result<EditorSceneDocument::Impl::PropertyPrefabSource, std::string>
    EditorSceneDocument::Impl::ReadPrefabForPropertyEdit(const AssetReference& asset)
    {
        using Result = Ant::Result<PropertyPrefabSource, std::string>;
        EditTimer timer(m_Timing.m_TemplateReadMs);
        auto source = ReadPrefab(m_Context.GetAssetRegistry(), asset, Services());
        if (!source)
            return Result::Failure(source.GetError());
        auto& value = source.GetValue();
        return Result::Success(PropertyPrefabSource{
            std::move(value.m_Prefab), std::move(value.m_Asset.m_SourceFile),
            AtomicFileWriter::ComputeFingerprint(value.m_Bytes)});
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

        auto prefab = MakePrefabDocument(*m_Impl->Snapshot(), actor);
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
        m_Impl->m_Timing = {};
        auto source = [&] {
            Impl::EditTimer timer(m_Impl->m_Timing.m_TemplateReadMs);
            return ReadPrefab(m_Impl->m_Context.GetAssetRegistry(), asset, m_Impl->Services());
        }();
        if (!source)
            return Ant::Status::Failure(source.GetError());
        Impl::Document local;
        local.m_SceneId = m_Impl->m_SceneId;
        auto placed = Ant::Serialization::PlacePrefab(local, source.GetValue().m_Prefab,
            CanonicalReference(source.GetValue().m_Asset));
        if (!placed)
            return Ant::Status::Failure(placed.GetError());
        {
            Impl::EditTimer timer(m_Impl->m_Timing.m_ValidationMs);
            const auto mapping = ValidatePrefabMapping(local.m_Actors.front(), local.m_PrefabInstances.front(),
                source.GetValue().m_Prefab);
            if (!mapping)
                return mapping;
        }
        if (!IsTransactionActive() && m_Impl->HasMatchingCachedPrefab(source.GetValue().m_Prefab, source.GetValue().m_Asset.m_Id))
            if (auto fast = m_Impl->TryPlacePrefab(local, AtomicFileWriter::ComputeFingerprint(source.GetValue().m_Bytes)))
                return *fast;
        return m_Impl->Apply([&](auto& doc, auto& selection) {
            selection = placed.GetValue();
            doc.m_ComponentOrder.insert(doc.m_ComponentOrder.end(), local.m_ComponentOrder.begin(), local.m_ComponentOrder.end());
            doc.m_Actors.push_back(std::move(local.m_Actors.front()));
            doc.m_PrefabInstances.push_back(std::move(local.m_PrefabInstances.front()));
            return Ant::Status::Success();
        }, {}, std::nullopt, nullptr, Impl::EditTarget::World, {}, m_Impl->m_Timing);
    }

    bool EditorSceneDocument::Impl::HasMatchingCachedPrefab(const PrefabDocument& source, const AssetId& asset) const
    {
        const auto dependencies = m_Ledger.GetDependencies();
        const auto dep = std::ranges::find_if(dependencies,
            [&](const auto& entry) { return entry.m_Reference.GetId() == asset; });
        if (dep == dependencies.end()) return false;
        const auto loaded = m_Context.GetAssetManager().ResolvePrefabDocument(dep->m_Handle);
        if (!loaded || loaded->m_Revision != source.m_Revision) return false;
        auto current = WritePrefabDocument(source, Services());
        auto loadedBytes = WritePrefabDocument(*loaded, Services());
        return current && loadedBytes && current.GetValue() == loadedBytes.GetValue();
    }

    Ant::Status EditorSceneDocument::Impl::ValidateActorPatchSource(const ActorPatch& patch, Digest* observed,
                                                                   bool* cachedMatches)
    {
        auto source = [&] {
            EditTimer timer(m_Timing.m_TemplateReadMs);
            return ReadPrefab(m_Context.GetAssetRegistry(), patch.m_Instance.m_Asset, Services());
        }();
        if (!source)
            return Ant::Status::Failure(source.GetError());
        const auto fingerprint = AtomicFileWriter::ComputeFingerprint(source.GetValue().m_Bytes);
        if (patch.m_TemplateDigest.IsValid() && fingerprint != patch.m_TemplateDigest)
            return Ant::Status::Failure("prefab changed on disk since the actor transaction: " +
                source.GetValue().m_Asset.m_SourceFile.string());
        EditTimer timer(m_Timing.m_ValidationMs);
        const auto checked = ValidatePrefabMapping(patch.m_Actor, patch.m_Instance, source.GetValue().m_Prefab);
        if (checked && observed)
            *observed = fingerprint;
        if (checked && cachedMatches)
            *cachedMatches = HasMatchingCachedPrefab(source.GetValue().m_Prefab, patch.m_Instance.m_Asset.GetId());
        return checked;
    }

    std::optional<PrefabInstance> EditorSceneDocument::GetPrefabInstance(SceneObjectId target) const
    {
        if (const auto* snapshot = m_Impl->Snapshot())
            if (const auto* instance = FindPrefabInstance(*snapshot, target))
                return *instance;
        return std::nullopt;
    }

    Ant::Status EditorSceneDocument::RefreshPrefab(SceneObjectId target, std::string_view expectedTemplateFingerprint)
    {
        return m_Impl->RefreshInstance(target, std::nullopt, expectedTemplateFingerprint);
    }

    Ant::Result<EditorPrefabDiff, std::string> EditorSceneDocument::PreviewPrefabRefresh(SceneObjectId target)
    {
        using Result = Ant::Result<EditorPrefabDiff, std::string>;
        const auto synced = m_Impl->SyncExternalChanges();
        if (!synced)
            return Result::Failure(synced.GetError());
        const auto* current = m_Impl->Snapshot();
        const auto* instance = FindPrefabInstance(*current, target);
        if (!instance)
            return Result::Failure("target is not a prefab instance");
        auto source = ReadPrefab(m_Impl->m_Context.GetAssetRegistry(), instance->m_Asset, m_Impl->Services());
        if (!source)
            return Result::Failure(source.GetError());
        const auto& prefab = source.GetValue().m_Prefab;
        const auto& base = prefab.m_Template.m_Actors.front();
        const auto actor = std::ranges::find(current->m_Actors, instance->m_Actor, &SceneActorRecord::m_Id);
        if (actor == current->m_Actors.end())
            return Result::Failure("expanded prefab actor was not found");

        EditorPrefabDiff diff{instance->m_Revision, prefab.m_Revision};
        diff.m_TemplateFingerprint = AtomicFileWriter::ComputeFingerprint(source.GetValue().m_Bytes).ToHexString();
        const auto properties = [&](SceneObjectId templateId, SceneObjectId instanceId,
                                    const auto& templateFields, const auto& oldFields) {
            for (const auto& field : templateFields)
            {
                const auto old = std::ranges::find(oldFields, field.m_Name, &ScenePropertyRecord::m_Name);
                if (old == oldFields.end())
                    diff.m_Items.push_back({"property-added", templateId, instanceId, field.m_Name});
                else if (instance->m_Overrides.contains({templateId, field.m_Name}))
                    diff.m_Items.push_back({old->m_DeclaredType == field.m_DeclaredType ? "override-retained" : "override-conflict",
                        templateId, instanceId, field.m_Name});
                else if (old->m_DeclaredType != field.m_DeclaredType ||
                         (field.m_DeclaredType == Ant::Reflection::PropertyValueType::SceneObjectReference
                            ? field.m_Value.AsSceneObjectReference().m_Id != FindTemplateObject(*instance, old->m_Value.AsSceneObjectReference().m_Id)
                            : !old->m_Value.IsSemanticallyEqual(field.m_Value)))
                    diff.m_Items.push_back({"default-changed", templateId, instanceId, field.m_Name});
            }
            for (const auto& old : oldFields)
                if (std::ranges::find(templateFields, old.m_Name, &ScenePropertyRecord::m_Name) == templateFields.end())
                    diff.m_Items.push_back({instance->m_Overrides.contains({templateId, old.m_Name}) ? "override-conflict" : "property-removed",
                        templateId, instanceId, old.m_Name});
        };
        properties(base.m_Id, actor->m_Id, base.m_Properties, actor->m_Properties);
        for (const auto& part : base.m_Components)
        {
            const auto mapped = instance->m_Mapping.find(part.m_Id);
            if (mapped == instance->m_Mapping.end())
            {
                diff.m_Items.push_back({"component-added", part.m_Id, {}, part.m_TypeName});
                continue;
            }
            const auto old = std::ranges::find(actor->m_Components, mapped->second, &SceneComponentRecord::m_Id);
            if (old == actor->m_Components.end())
                continue;
            if (old->m_TypeName != part.m_TypeName)
                diff.m_Items.push_back({"component-type-changed", part.m_Id, old->m_Id, part.m_TypeName});
            if (FindTemplateObject(*instance, old->m_ParentId) != part.m_ParentId || old->m_SiblingOrder != part.m_SiblingOrder)
                diff.m_Items.push_back({"attachment-changed", part.m_Id, old->m_Id, part.m_TypeName});
            properties(part.m_Id, old->m_Id, part.m_Properties, old->m_Properties);
        }
        for (const auto& old : actor->m_Components)
        {
            if (instance->m_LocalComponents.contains(old.m_Id))
                continue;
            const auto templateId = FindTemplateObject(*instance, old.m_Id);
            if (std::ranges::find(base.m_Components, templateId, &SceneComponentRecord::m_Id) == base.m_Components.end())
            {
                diff.m_Items.push_back({"component-removed", templateId, old.m_Id, old.m_TypeName});
                for (const auto& key : instance->m_Overrides)
                    if (key.m_TemplateObject == templateId)
                        diff.m_Items.push_back({"override-conflict", templateId, old.m_Id, key.m_Property});
            }
        }
        Impl::Document local;
        local.m_Actors.push_back(*actor);
        local.m_PrefabInstances.push_back(*instance);
        for (const auto& part : actor->m_Components)
            local.m_ComponentOrder.push_back(part.m_Id);
        const auto valid = Ant::Serialization::RefreshPrefab(local, local.m_PrefabInstances.front(), prefab);
        if (!valid)
            diff.m_BlockingError = valid.GetError();
        return Result::Success(std::move(diff));
    }

    Ant::Status EditorSceneDocument::Impl::RefreshInstance(Id target, std::optional<std::string_view> revert,
                                                         std::string_view expectedTemplateFingerprint)
    {
        const auto synced = SyncExternalChanges();
        if (!synced)
            return synced;
        const auto* current = FindPrefabInstance(*Snapshot(), target);
        if (!current)
            return Ant::Status::Failure("target is not a prefab instance");
        auto source = ReadPrefab(m_Context.GetAssetRegistry(), current->m_Asset, Services());
        if (!source)
            return Ant::Status::Failure(source.GetError());
        auto& asset = source.GetValue();
        if (!expectedTemplateFingerprint.empty() &&
            AtomicFileWriter::ComputeFingerprint(asset.m_Bytes).ToHexString() != expectedTemplateFingerprint)
            return Ant::Status::Failure("prefab changed on disk after the refresh preview");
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
        const auto* instance = FindPrefabInstance(*m_Impl->Snapshot(), target);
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
        auto checked = ValidatePrefabMapping(*m_Impl->Snapshot(), *instance, assetData.m_Prefab);
        if (!checked)
            return checked;
        const auto promoted = PromotePrefabOverride(*m_Impl->Snapshot(), *instance, assetData.m_Prefab, key);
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
