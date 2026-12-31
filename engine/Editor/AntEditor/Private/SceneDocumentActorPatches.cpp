#include "EditorSceneDocumentImpl.h"

#include "Actor.h"
#include "HeightfieldColliderComponent.h"
#include "SceneComponent.h"
#include "StaticMeshComponent.h"

#include <algorithm>

namespace Ant::Editor
{
    namespace
    {
        using namespace Ant::Serialization;
        using namespace Ant::Scene;
        using Ant::Reflection::PropertyValueType;

        template <class F> bool AnyProperty(const SceneActorRecord& actor, F predicate)
        {
            return std::ranges::any_of(actor.m_Properties, predicate) ||
                   std::ranges::any_of(actor.m_Components, [&](const auto& component) {
                       return std::ranges::any_of(component.m_Properties, predicate);
                   });
        }

        template <class F> void ForEachProperty(const SceneActorRecord& actor, F&& call)
        {
            for (const auto& property : actor.m_Properties)
                call(property);
            for (const auto& component : actor.m_Components)
                for (const auto& property : component.m_Properties)
                    call(property);
        }

        bool Unbound(std::string_view path) noexcept
        {
            return path.empty() || path == "None";
        }

        const Ant::Asset::AssetData* ResolveAsset(const Ant::Asset::AssetRegistry& registry,
                                                  std::string_view text)
        {
            const auto ref = Ant::Asset::AssetReference::Parse(text);
            if (!ref || !ref.GetValue().IsValid())
                return nullptr;
            const auto& value = ref.GetValue();
            const auto* asset = value.IsPersistent() ? registry.FindById(value.GetId())
                                                     : registry.FindByPath(value.GetAssetPath());
            return asset && (value.GetTypeHint() == Ant::Asset::AssetType::Unknown ||
                             value.GetTypeHint() == asset->m_Type)
                       ? asset
                       : nullptr;
        }

        std::optional<std::map<Ant::Asset::AssetId, std::size_t>> AssetUses(
            const Ant::Asset::AssetRegistry& registry, const SceneActorRecord& actor,
            const Ant::Asset::AssetReference& prefab)
        {
            std::map<Ant::Asset::AssetId, std::size_t> uses{{prefab.GetId(), 1}};
            bool valid = true;
            ForEachProperty(actor, [&](const auto& property) {
                if (property.m_DeclaredType != PropertyValueType::AssetReference ||
                    Unbound(property.m_Value.AsAssetReference().m_Path))
                    return;
                if (const auto* asset =
                        ResolveAsset(registry, property.m_Value.AsAssetReference().m_Path))
                    ++uses[asset->m_Id];
                else
                    valid = false;
            });
            return valid ? std::optional(std::move(uses)) : std::nullopt;
        }

        Ant::Asset::AssetHandle FindBinding(
            const Ant::Asset::AssetRegistry& registry,
            std::span<const Ant::Asset::AssetAcquisitionRecord> dependencies,
            const SceneComponentRecord& part, std::string_view name)
        {
            const auto field =
                std::ranges::find(part.m_Properties, name, &ScenePropertyRecord::m_Name);
            if (field == part.m_Properties.end() ||
                field->m_DeclaredType != PropertyValueType::AssetReference ||
                Unbound(field->m_Value.AsAssetReference().m_Path))
                return {};
            const auto* asset = ResolveAsset(registry, field->m_Value.AsAssetReference().m_Path);
            if (!asset)
                return {};
            const auto entry = std::ranges::find_if(dependencies, [&](const auto& dep) {
                return dep.m_Reference.GetId() == asset->m_Id;
            });
            return entry == dependencies.end() ? Ant::Asset::AssetHandle{} : entry->m_Handle;
        }

        SceneDocument CopyAuthoringState(const SceneDocument& source)
        {
            const auto properties = [](const auto& from) {
                std::vector<ScenePropertyRecord> output;
                output.reserve(from.size());
                for (const auto& field : from)
                    output.push_back({field.m_Name, field.m_DeclaredType, field.m_Value, {}});
                return output;
            };
            SceneDocument target;
            target.m_FileVersion = source.m_FileVersion;
            target.m_SceneId = source.m_SceneId;
            target.m_SourceName = source.m_SourceName;
            target.m_bMigratedFromLegacy = source.m_bMigratedFromLegacy;
            target.m_bNormalized = source.m_bNormalized;
            target.m_bRequiresV2Save = source.m_bRequiresV2Save;
            target.m_ComponentOrder = source.m_ComponentOrder;
            target.m_PrefabInstances = source.m_PrefabInstances;
            target.m_LegacyGameplayBindingDigest = source.m_LegacyGameplayBindingDigest;
            target.m_EditorFolders = source.m_EditorFolders;
            target.m_Actors.reserve(source.m_Actors.size() + 1);
            for (const auto& actor : source.m_Actors)
            {
                SceneActorRecord row{actor.m_Id,
                                     actor.m_TypeName,
                                     actor.m_Label,
                                     properties(actor.m_Properties),
                                     actor.m_RootComponentId,
                                     {},
                                     {}};
                row.m_EditorFolder = actor.m_EditorFolder;
                row.m_Components.reserve(actor.m_Components.size());
                for (const auto& part : actor.m_Components)
                    row.m_Components.push_back({part.m_Id,
                                                part.m_TypeName,
                                                part.m_OwnerId,
                                                part.m_ParentId,
                                                part.m_SiblingOrder,
                                                properties(part.m_Properties),
                                                {}});
                target.m_Actors.push_back(std::move(row));
            }
            return target;
        }

        std::size_t StripSourcesAndCount(SceneActorRecord& actor, const PrefabInstance& instance)
        {
            const auto rows = [](auto& properties) {
                std::size_t bytes = properties.capacity() * sizeof(ScenePropertyRecord);
                for (auto& property : properties)
                {
                    property.m_Source = {};
                    bytes += property.m_Name.capacity();
                    if (property.m_DeclaredType == PropertyValueType::String)
                        bytes += property.m_Value.AsString().capacity();
                    else if (property.m_DeclaredType == PropertyValueType::AssetReference)
                        bytes += property.m_Value.AsAssetReference().m_Path.capacity();
                }
                return bytes;
            };
            actor.m_Source = {};
            auto bytes =
                actor.m_Label.capacity() + actor.m_TypeName.capacity() + actor.m_EditorFolder.capacity() + rows(actor.m_Properties) +
                actor.m_Components.capacity() * sizeof(SceneComponentRecord) +
                instance.m_Asset.ToSerializedString().size() +
                instance.m_Mapping.size() * (sizeof(SceneObjectId) * 2 + 4 * sizeof(void*)) +
                instance.m_LocalComponents.size() * (sizeof(SceneObjectId) + 4 * sizeof(void*));
            for (const auto& key : instance.m_Overrides)
                bytes += sizeof(key) + key.m_Property.capacity() + 4 * sizeof(void*);
            for (auto& part : actor.m_Components)
            {
                part.m_Source = {};
                bytes += part.m_TypeName.capacity() + rows(part.m_Properties);
            }
            return bytes;
        }

        Ant::Status MutationError(std::string_view phase, WorldMutationError error)
        {
            return Ant::Status::Failure(std::string(phase) + " failed (World mutation " +
                                        std::to_string(static_cast<int>(error)) + ")");
        }
    } // namespace

    Ant::Status EditorSceneDocument::Impl::EnsureImage()
    {
        if (!m_ImageInvalid)
            return Ant::Status::Success();
        EditTimer timer(m_Timing.m_ValidationMs);
        auto validated = ValidateSceneDocument(Document(*m_Working), Services());
        if (!validated)
            return Ant::Status::Failure(DescribeSceneFailure(validated.GetError()));
        auto bytes = WriteSceneDocument(validated.GetValue());
        if (!bytes)
            return Ant::Status::Failure(DescribeSceneFailure(bytes.GetError()));
        m_Image.swap(bytes.GetValue());
        m_ImageDigest = Ant::IO::AtomicFileWriter::ComputeFingerprint(m_Image);
        m_ImageInvalid = false;
        return Ant::Status::Success();
    }

    EditorSceneDocument::Impl::Document& EditorSceneDocument::Impl::WorkingDocument()
    {
        if (!m_Working)
        {
            // Start an editable image once per structural document revision.
            EditTimer timer(m_Timing.m_DocumentCopyMs);
            m_Working.emplace(CopyAuthoringState(*m_Snapshot));
            m_Snapshot.Reset();
        }
        return *m_Working;
    }

    void EditorSceneDocument::Impl::RebuildIndex()
    {
        if (m_Index)
            return;
        EditTimer timer(m_Timing.m_IndexMs);
        DocumentIndex index;
        const auto& doc = *Snapshot();
        index.m_Actors.reserve(doc.m_Actors.size());
        index.m_RootRows.reserve(doc.m_Actors.size());
        index.m_PrefabRows.resize(doc.m_Actors.size(),doc.m_PrefabInstances.size());
        index.m_Components.reserve(doc.m_ComponentOrder.size());
        index.m_ComponentRows.reserve(doc.m_ComponentOrder.size());
        index.m_Instances.reserve(doc.m_PrefabInstances.size());
        const auto& registry = m_Context.GetAssetRegistry();
        std::unordered_map<std::string_view, const Ant::Asset::AssetData*> resolvedAssets;
        for (std::size_t i = 0; i < doc.m_Actors.size(); ++i)
        {
            const auto& actor = doc.m_Actors[i];
            index.m_Actors.emplace(actor.m_Id, i);
            auto root=actor.m_Components.size();
            for (std::size_t j = 0; j < actor.m_Components.size(); ++j)
            {
                index.m_ComponentRows.emplace(actor.m_Components[j].m_Id, std::pair{i,j});
                if(actor.m_Components[j].m_Id==actor.m_RootComponentId) root=j;
            }
            index.m_RootRows.push_back(root);
            index.m_HasObjectReferences |= AnyProperty(actor, [](const auto& property) {
                return property.m_DeclaredType == PropertyValueType::SceneObjectReference;
            });
            ForEachProperty(actor, [&](const auto& property) {
                if (property.m_DeclaredType != PropertyValueType::AssetReference ||
                    Unbound(property.m_Value.AsAssetReference().m_Path))
                    return;
                const std::string_view path = property.m_Value.AsAssetReference().m_Path;
                const auto [it, inserted] = resolvedAssets.try_emplace(path, nullptr);
                if (inserted)
                    it->second = ResolveAsset(registry, path);
                if (it->second)
                    ++index.m_AssetUses[it->second->m_Id];
            });
        }
        for (std::size_t i = 0; i < doc.m_ComponentOrder.size(); ++i)
            index.m_Components.emplace(doc.m_ComponentOrder[i], i);
        for (std::size_t i = 0; i < doc.m_PrefabInstances.size(); ++i)
        {
            const auto& instance = doc.m_PrefabInstances[i];
            index.m_Instances.emplace(instance.m_Actor, i);
            if(const auto row=index.m_Actors.find(instance.m_Actor);row!=index.m_Actors.end())
                index.m_PrefabRows[row->second]=i;
            ++index.m_AssetUses[instance.m_Asset.GetId()];
        }
        m_Index.emplace(std::move(index));
    }

    std::optional<Ant::Status> EditorSceneDocument::Impl::TryPlacePrefab(Document local,
                                                                         Digest source)
    {
        if (m_Group || AnyProperty(local.m_Actors.front(), [](const auto& property) {
                return property.m_DeclaredType == PropertyValueType::SceneObjectReference;
            }))
            return std::nullopt;
        const auto synced = SyncExternalChanges();
        if (!synced)
            return synced;
        RebuildIndex();
        const auto& instance = local.m_PrefabInstances.front();
        // The existing acquisition ledger remains valid while the set of dependent
        // assets is unchanged. Introducing a new dependency uses full publication.
        const auto dependencies = m_Ledger.GetDependencies();
        const auto uses =
            AssetUses(m_Context.GetAssetRegistry(), local.m_Actors.front(), instance.m_Asset);
        if (m_Index->m_HasObjectReferences || !uses ||
            std::ranges::any_of(*uses, [&](const auto& use) {
                return !m_Index->m_AssetUses.contains(use.first) ||
                       std::ranges::none_of(dependencies, [&](const auto& dep) {
                           return dep.m_Reference.GetId() == use.first &&
                                  m_Context.GetAssetManager().IsLoaded(dep.m_Handle);
                       });
            }))
            return std::nullopt;
        const auto* current = Snapshot();
        ActorPatch patch;
        patch.m_Actor = std::move(local.m_Actors.front());
        patch.m_Instance = std::move(local.m_PrefabInstances.front());
        patch.m_ActorIndex = current->m_Actors.size();
        patch.m_InstanceIndex = current->m_PrefabInstances.size();
        patch.m_Insert = true;
        patch.m_TemplateDigest = source;
        for (auto component : local.m_ComponentOrder)
            patch.m_Components.emplace_back(
                current->m_ComponentOrder.size() + patch.m_Components.size(), component);
        const auto selected = patch.m_Actor.m_Id;
        return CommitActorPatch(std::move(patch), selected);
    }

    std::optional<Ant::Status> EditorSceneDocument::Impl::TryDeletePrefab(Id actor)
    {
        if (m_Group)
            return std::nullopt;
        const auto synced = SyncExternalChanges();
        if (!synced)
            return synced;
        RebuildIndex();
        const auto instanceAt = m_Index->m_Instances.find(actor);
        if (m_Index->m_HasObjectReferences || instanceAt == m_Index->m_Instances.end())
            return std::nullopt;
        const auto* current = Snapshot();
        const auto& instance = current->m_PrefabInstances[instanceAt->second];
        const auto actorAt = m_Index->m_Actors.at(actor);
        const auto& record = current->m_Actors[actorAt];
        const auto uses = AssetUses(m_Context.GetAssetRegistry(), record, instance.m_Asset);
        if (!uses || std::ranges::any_of(*uses, [&](const auto& use) {
                const auto count = m_Index->m_AssetUses.find(use.first);
                return count == m_Index->m_AssetUses.end() || count->second <= use.second;
            }))
            return std::nullopt;
        ActorPatch patch;
        patch.m_Actor = record;
        patch.m_Instance = instance;
        patch.m_ActorIndex = actorAt;
        patch.m_InstanceIndex = instanceAt->second;
        for (const auto& component : record.m_Components)
            patch.m_Components.emplace_back(m_Index->m_Components.at(component.m_Id),
                                            component.m_Id);
        std::ranges::sort(patch.m_Components, {}, &std::pair<std::size_t, Id>::first);
        bool cachedMatches = false;
        const auto source =
            ValidateActorPatchSource(patch, &patch.m_TemplateDigest, &cachedMatches);
        if (!source)
            return source;
        if (!cachedMatches)
            return std::nullopt;
        return CommitActorPatch(std::move(patch), Selection() == actor ? Id{} : Selection());
    }

    Ant::Status EditorSceneDocument::Impl::CommitActorPatch(ActorPatch patch, Id after)
    {
        auto change = Ant::MakeUnique<Change>();
        patch.m_Bytes = StripSourcesAndCount(patch.m_Actor, patch.m_Instance) +
                        patch.m_Components.capacity() * sizeof(std::pair<std::size_t, Id>);
        change->m_SelectionBefore = Selection();
        change->m_SelectionAfter = after;
        change->m_Actor.emplace(std::move(patch));
        if (change->Cost() > MaxHistoryBytes)
            return Ant::Status::Failure("the change exceeds the document undo memory budget");
        const auto result = ApplyActorPatch(*change->m_Actor, change->m_Actor->m_Insert);
        if (!result)
            return result;
        AppendHistory(std::move(change));
        RestoreSelection(after);
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::Impl::StageActors(Ant::Scene::WorldMutationBatch& batch,
        std::span<const SceneActorRecord> rows, std::size_t actorIndex,
        std::span<const std::pair<std::size_t, Id>> order) const
    {
        // The global component sequence may interleave actors. A component's
        // insertion position in its owner includes only already staged siblings.
        struct Part {std::size_t actor, slot;};
        std::unordered_map<Id, Part> parts;
        parts.reserve(order.size());
        std::vector<std::vector<bool>> seen;
        seen.reserve(rows.size());
        for (std::size_t i=0;i<rows.size();++i)
        {
            const auto& row=rows[i];
            auto added=batch.StageCreate(WorldMutationActorCreate{row.m_TypeName,row.m_Label,
                WorldMutationIdClaim::FreshExplicit(row.m_Id),actorIndex+i});
            if(!added) return MutationError("stage actor creation",added.GetError());
            seen.emplace_back(row.m_Components.size());
            for(std::size_t j=0;j<row.m_Components.size();++j)
                if(!parts.emplace(row.m_Components[j].m_Id,Part{i,j}).second)
                    return Ant::Status::Failure("duplicate component in actor transaction");
        }
        if(parts.size()!=order.size()) return Ant::Status::Failure("incomplete component order");
        for(const auto& [globalIndex,id]:order)
        {
            const auto found=parts.find(id);
            if(found==parts.end()) return Ant::Status::Failure("missing component in actor transaction");
            const auto [owner,slot]=found->second;
            if(seen[owner][slot]) return Ant::Status::Failure("duplicate component in actor order");
            const auto& row=rows[owner];
            const auto& part=row.m_Components[slot];
            const auto first=seen[owner].begin();
            const auto ownerIndex=static_cast<std::size_t>(std::count(first,first+slot,true));
            const auto component=batch.StageCreate(WorldMutationComponentCreate{
                row.m_Id,part.m_TypeName,WorldMutationIdClaim::FreshExplicit(id),ownerIndex,globalIndex});
            if(!component) return MutationError("stage component creation",component.GetError());
            seen[owner][slot]=true;
        }
        for(const auto& row:rows)
        {
            if (row.m_RootComponentId.IsValid())
            {
                const auto root = batch.SetRoot(row.m_Id, row.m_RootComponentId);
                if (!root)
                    return MutationError("stage actor root", root.GetError());
            }
            std::vector<const SceneComponentRecord*> links;
            for (const auto& component : row.m_Components)
                if (component.m_ParentId.IsValid())
                    links.push_back(&component);
            std::ranges::sort(links, {}, [](const auto* row) { return row->m_SiblingOrder; });
            for (const auto* link : links)
            {
                const auto attached = batch.Reparent(
                    {link->m_Id, link->m_ParentId, static_cast<std::size_t>(link->m_SiblingOrder)});
                if (!attached)
                    return MutationError("stage component attachment", attached.GetError());
            }
            const auto write = [&](Id id, const std::string& type, const auto& properties) {
                for (const auto& field : properties)
                {
                    const auto& types = *Services().m_TypeRegistry;
                    const auto* declaring = types.FindType(type);
                    while (declaring && !declaring->FindProperty(field.m_Name))
                        declaring = declaring->GetBaseType()
                                        ? types.FindType(*declaring->GetBaseType())
                                        : nullptr;
                    const auto key = declaring ? types.ResolveFrozenPropertyIdentity(
                                                     declaring->GetName(), field.m_Name)
                                               : std::nullopt;
                    if (!key)
                        return Ant::Status::Failure("could not resolve authored property " +
                                                    field.m_Name);
                    // The scene format uses an empty path for an unset slot. Reflection reads
                    // it back through AssetReference::ToSerializedString as "None". Stage
                    // that exact spelling so the transaction still checks the round trip.
                    const bool emptyReference=field.m_DeclaredType==PropertyValueType::AssetReference &&
                        field.m_Value.AsAssetReference().m_Path.empty();
                    const auto staged = batch.StageAuthoredProperty({id, *key, emptyReference ?
                        Ant::Reflection::PropertyValue::FromAssetReference(Ant::Asset::AssetReference{}.ToSerializedString())
                        : field.m_Value});
                    if (!staged)
                        return MutationError(field.m_Name, staged.GetError());
                }
                return Ant::Status::Success();
            };
            auto staged = write(row.m_Id, row.m_TypeName, row.m_Properties);
            if (!staged)
                return staged;
            for (const auto& part : row.m_Components)
            {
                staged = write(part.m_Id, part.m_TypeName, part.m_Properties);
                if (!staged)
                    return staged;
                const auto* component = batch.ResolveComponent(part.m_Id);
                if (const auto* heightfield = dynamic_cast<const HeightfieldColliderComponent*>(component))
                {
                    const auto handle = FindBinding(m_Context.GetAssetRegistry(), m_Ledger.GetDependencies(),
                        part, "Heightfield");
                    if (heightfield->GetHeightfieldReference().IsValid() &&
                        !m_Context.GetAssetManager().ResolveHeightfield(handle))
                        return Ant::Status::Failure("prefab heightfield is missing from the active asset ledger");
                    const auto bound = batch.BindProvisionalHeightfieldAsset(part.m_Id, handle);
                    if (!bound)
                        return MutationError("bind prefab heightfield dependency", bound.GetError());
                }
                if (dynamic_cast<const StaticMeshComponent*>(component))
                {
                    const auto& registry = m_Context.GetAssetRegistry();
                    const auto dependencies = m_Ledger.GetDependencies();
                    const auto mesh = FindBinding(registry, dependencies, part, "StaticMesh");
                    const auto material = FindBinding(registry, dependencies, part, "Material");
                    const auto missingBinding = [&](std::string_view name,
                                                    Ant::Asset::AssetHandle handle) {
                        const auto field = std::ranges::find(part.m_Properties, name,
                                                             &ScenePropertyRecord::m_Name);
                        return field != part.m_Properties.end() &&
                               field->m_DeclaredType == PropertyValueType::AssetReference &&
                               !Unbound(field->m_Value.AsAssetReference().m_Path) &&
                               !m_Context.GetAssetManager().IsLoaded(handle);
                    };
                    if (missingBinding("StaticMesh", mesh) || missingBinding("Material", material))
                        return Ant::Status::Failure(
                            "prefab mesh or material is missing from the active asset ledger");
                    const auto bound = batch.BindProvisionalMeshAssets(part.m_Id, mesh, material);
                    if (!bound)
                        return MutationError("bind prefab render dependencies", bound.GetError());
                }
            }
        }
        return Ant::Status::Success();
    }

    std::optional<Ant::Status> EditorSceneDocument::Impl::TryAppend(
        const Document& next, Id primary, const std::vector<Id>* selected, std::string_view label)
    {
        const auto& prior=*Snapshot();
        if (m_Group || next.m_Actors.size()<=prior.m_Actors.size() ||
            next.m_ComponentOrder.size()<prior.m_ComponentOrder.size() ||
            next.m_EditorFolders!=prior.m_EditorFolders || !next.m_PrefabInstances.empty() ||
            !prior.m_PrefabInstances.empty() || next.m_SceneId!=prior.m_SceneId)
            return std::nullopt;
        // Only the append-only commands enter here. The complete candidate has
        // already passed schema, ownership, collider and reference validation.
        // New dependencies, templates or reference fixups use full publication.
        RebuildIndex();
        if(m_Index->m_HasObjectReferences) return std::nullopt;
        const auto dependencies=m_Ledger.GetDependencies();
        const auto& registry=m_Context.GetAssetRegistry();
        const auto requiresPublication=[&](const ScenePropertyRecord& field){
            if(field.m_DeclaredType==PropertyValueType::SceneObjectReference) return true;
            if(field.m_DeclaredType!=PropertyValueType::AssetReference) return false;
            const auto& path=field.m_Value.AsAssetReference().m_Path;
            if(Unbound(path)) return false;
            const auto* asset=ResolveAsset(registry,path);
            return !asset || !m_Index->m_AssetUses.contains(asset->m_Id) ||
                std::ranges::none_of(dependencies,[&](const auto& dep){
                    return dep.m_Reference.GetId()==asset->m_Id && m_Context.GetAssetManager().IsLoaded(dep.m_Handle);
                });
        };
        // Some managed and custom fields require a full reflected publication.
        // Choose the path before staging anything. Validation failures on the
        // incremental path are never retried against the live world.
        const auto& types=*Services().m_TypeRegistry;
        const auto stageable=[&](const auto& item) {
            using namespace Ant::Reflection;
            const auto* type=types.FindType(item.m_TypeName);
            return type && std::ranges::all_of(item.m_Properties,[&](const auto& field) {
                const auto* property=type->FindPropertyRecursive(types,field.m_Name);
                return property && property->HasPreparedStagedWrite() && property->HasGetter() &&
                    property->HasSetter() && !property->HasFlag(PropertyFlags::ReadOnly) &&
                    (property->HasFlag(PropertyFlags::Serializable) ||
                     property->GetTransactionPolicy()==PropertyTransactionPolicy::AutomaticValue);
            });
        };
        const auto rows=std::span(next.m_Actors).subspan(prior.m_Actors.size());
        for(const auto& row:rows)
            if(AnyProperty(row,requiresPublication) || !stageable(row) ||
               !std::ranges::all_of(row.m_Components,stageable)) return std::nullopt;
        auto change=Ant::MakeUnique<Change>();
        change->m_Description=label.empty()?"Add actor":std::string(label);
        change->m_SelectionBefore=Selection();
        change->m_SelectionAfter=primary;
        change->m_AdditionalBefore=AdditionalSelection();
        if(selected && !selected->empty())
            change->m_AdditionalAfter.assign(selected->begin(),selected->end()-1);
        change->m_Append=Ant::MakeUnique<AppendPatch>();
        auto& patch=*change->m_Append;
        patch.m_ActorIndex=prior.m_Actors.size();
        patch.m_ComponentIndex=prior.m_ComponentOrder.size();
        patch.m_Actors.assign(rows.begin(),rows.end());
        patch.m_Components.reserve(next.m_ComponentOrder.size()-patch.m_ComponentIndex);
        for(auto i=patch.m_ComponentIndex;i<next.m_ComponentOrder.size();++i)
            patch.m_Components.emplace_back(i,next.m_ComponentOrder[i]);
        patch.m_Bytes=sizeof(AppendPatch)+patch.m_Actors.capacity()*sizeof(SceneActorRecord)+
            patch.m_Components.capacity()*sizeof(std::pair<std::size_t,Id>);
        for(auto& row:patch.m_Actors) patch.m_Bytes+=StripSourcesAndCount(row,{});
        if(change->Cost()>MaxHistoryBytes) return std::nullopt;
        if(auto applied=ApplyAppend(*change,true);!applied) return applied;
        AppendHistory(std::move(change));
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::Impl::ApplyAppend(const Change& change, bool insert)
    {
        const auto& patch=*change.m_Append;
        auto& doc=WorkingDocument();
        auto& world=m_Context.GetWorld();
        const auto& additional=insert?change.m_AdditionalAfter:change.m_AdditionalBefore;
        std::vector<Ant::Scene::ActorHandle> handles;
        handles.reserve(additional.size());
        if(doc.m_Actors.size()!=patch.m_ActorIndex+(insert?0:patch.m_Actors.size()) ||
           doc.m_ComponentOrder.size()!=patch.m_ComponentIndex+(insert?0:patch.m_Components.size()))
            return Ant::Status::Failure("scene order diverged from the recorded append");
        std::vector<SceneActorRecord> records;
        if(insert)
        {
            // Finish every allocation before publication. The document switches
            // to the validated rows only after World accepts the entire batch.
            records=patch.m_Actors;
            doc.m_Actors.reserve(doc.m_Actors.size()+records.size());
            doc.m_ComponentOrder.reserve(doc.m_ComponentOrder.size()+patch.m_Components.size());
        }
        else
        {
            for(std::size_t i=0;i<patch.m_Actors.size();++i)
                if(doc.m_Actors[patch.m_ActorIndex+i].m_Id!=patch.m_Actors[i].m_Id)
                    return Ant::Status::Failure("actor diverged from the recorded append");
            for(const auto& [pos,id]:patch.m_Components)
                if(doc.m_ComponentOrder[pos]!=id)
                    return Ant::Status::Failure("component diverged from the recorded append");
        }
        EditTimer timer(m_Timing.m_WorldPublicationMs);
        auto opened=world.BeginMutationBatch();
        if(!opened) return MutationError("begin actor append",opened.GetError());
        auto& batch=opened.GetValue();
        if(insert)
        {
            if(auto added=StageActors(batch,records,patch.m_ActorIndex,patch.m_Components);!added)
                return added;
        }
        else
        {
            for(auto it=patch.m_Actors.rbegin();it!=patch.m_Actors.rend();++it)
            {
                auto removed=batch.StageDelete(it->m_Id);
                if(!removed) return MutationError("stage actor removal",removed.GetError());
            }
        }
        auto prepared=std::move(batch).PrepareCommit();
        if(!prepared) return MutationError("prepare actor append",prepared.GetError());
        const auto committed=world.CommitPreparedMutation(std::move(prepared.GetValue()));
        if(!committed.m_bPublished)
            return Ant::Status::Failure("could not publish the actor group");
        if(insert)
        {
            for(auto& actor:records) doc.m_Actors.push_back(std::move(actor));
            for(const auto& part:patch.m_Components) doc.m_ComponentOrder.push_back(part.second);
        }
        else
        {
            doc.m_Actors.resize(patch.m_ActorIndex);
            doc.m_ComponentOrder.resize(patch.m_ComponentIndex);
        }
        m_Index.reset();
        ResetCleanFields();
        m_ImageInvalid=true;
        m_WorldRevision=committed.m_ResultMutationRevision;
        m_Timing.m_AffectedObjects=patch.m_Actors.size()+patch.m_Components.size();
        RestoreSelection(insert?change.m_SelectionAfter:change.m_SelectionBefore,additional,std::move(handles));
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::Impl::ApplyActorPatch(const ActorPatch& patch, bool insert)
    {
        m_Timing.m_AffectedObjects = 1 + patch.m_Components.size();
        auto& world = m_Context.GetWorld();
        std::optional<SceneActorRecord> actor;
        std::optional<PrefabInstance> instance;
        auto& doc = WorkingDocument();
        {
            EditTimer timer(m_Timing.m_DocumentCopyMs);
            if (insert)
            {
                actor = patch.m_Actor;
                instance = patch.m_Instance;
                const auto reserve = [](auto& list, std::size_t append) {
                    const auto needed = list.size() + append;
                    if (needed > list.capacity())
                    {
                        const auto headroom =
                            std::min(list.capacity() / 2, list.max_size() - list.capacity());
                        list.reserve(std::max(needed, list.capacity() + headroom));
                    }
                };
                reserve(doc.m_Actors, 1);
                reserve(doc.m_PrefabInstances, 1);
                reserve(doc.m_ComponentOrder, patch.m_Components.size());
            }
        }

        if (insert ? patch.m_ActorIndex > doc.m_Actors.size() ||
                         patch.m_InstanceIndex > doc.m_PrefabInstances.size()
                   : patch.m_ActorIndex >= doc.m_Actors.size() ||
                         patch.m_InstanceIndex >= doc.m_PrefabInstances.size() ||
                         doc.m_Actors[patch.m_ActorIndex].m_Id != patch.m_Actor.m_Id ||
                         doc.m_PrefabInstances[patch.m_InstanceIndex].m_Actor != patch.m_Actor.m_Id)
            return Ant::Status::Failure("document order diverged from the actor transaction");
        const auto match = [&](std::size_t index) {
            const auto [position, component] = patch.m_Components[index];
            return insert ? position <= doc.m_ComponentOrder.size() + index
                          : position < doc.m_ComponentOrder.size() &&
                                doc.m_ComponentOrder[position] == component;
        };
        for (std::size_t index = 0; index < patch.m_Components.size(); ++index)
            if (!match(index))
                return Ant::Status::Failure("component order diverged from the actor transaction");

        EditTimer timer(m_Timing.m_WorldPublicationMs);
        auto opened = world.BeginMutationBatch();
        if (!opened)
            return MutationError("begin actor transaction", opened.GetError());
        auto& batch = opened.GetValue();
        if (!insert)
        {
            const auto staged = batch.StageDelete(patch.m_Actor.m_Id);
            if (!staged)
                return MutationError("stage actor deletion", staged.GetError());
        }
        else
        {
            auto staged=StageActors(batch,std::span(&*actor,1),patch.m_ActorIndex,patch.m_Components);
            if(!staged) return staged;
        }
        auto prepared = std::move(batch).PrepareCommit();
        if (!prepared)
            return MutationError("prepare actor transaction", prepared.GetError());
        timer.Stop();
        {
            EditTimer templateTime(m_Timing.m_TemplateReadMs);
            const auto* source =
                m_Context.GetAssetRegistry().FindById(patch.m_Instance.m_Asset.GetId());
            if (!source)
                return Ant::Status::Failure("prefab was removed during the actor transaction");
            const auto bytes = Ant::Asset::ReadAssetSourceFile(source->m_SourceFile);
            if (!bytes || Ant::IO::AtomicFileWriter::ComputeFingerprint(bytes.GetValue()) !=
                              patch.m_TemplateDigest)
                return Ant::Status::Failure("prefab changed on disk during the actor transaction");
        }
        EditTimer publishTimer(m_Timing.m_WorldPublicationMs);
        const auto committed = world.CommitPreparedMutation(std::move(prepared.GetValue()));
        if (!committed.m_bPublished)
            return Ant::Status::Failure("actor transaction could not publish (status " +
                                        std::to_string(static_cast<int>(committed.m_Status)) + ")");

        if (insert)
        {
            doc.m_Actors.insert(doc.m_Actors.begin() + patch.m_ActorIndex, std::move(*actor));
            doc.m_PrefabInstances.insert(doc.m_PrefabInstances.begin() + patch.m_InstanceIndex,
                                         std::move(*instance));
            for (const auto& [position, id] : patch.m_Components)
                doc.m_ComponentOrder.insert(doc.m_ComponentOrder.begin() + position, id);
        }
        else
        {
            doc.m_Actors.erase(doc.m_Actors.begin() + patch.m_ActorIndex);
            doc.m_PrefabInstances.erase(doc.m_PrefabInstances.begin() + patch.m_InstanceIndex);
            for (auto component = patch.m_Components.rbegin();
                 component != patch.m_Components.rend(); ++component)
                doc.m_ComponentOrder.erase(doc.m_ComponentOrder.begin() + component->first);
        }
        m_Index.reset();
        ResetCleanFields();
        m_ImageInvalid = true;
        m_WorldRevision = committed.m_ResultMutationRevision;
        return Ant::Status::Success();
    }
} // namespace Ant::Editor
