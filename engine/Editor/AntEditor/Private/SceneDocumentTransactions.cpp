#include "EditorSceneDocumentImpl.h"

#include "Actor.h"
#include "ActorComponent.h"
#include "SceneReflection.h"
#include "TypeRegistry.h"

#include <algorithm>

namespace Ant::Editor
{
    using namespace Ant::Serialization;
    using Ant::Scene::SceneObjectId;

    EditorSceneDocument::Impl::Impl(EditorContext& context) : m_Context(context)
    {
        // Leave a staging slot so publishing a successful edit never grows the history.
        m_History.reserve(MaxChanges + 1);
    }

    SceneValidationServices EditorSceneDocument::Impl::Services() const noexcept
    {
        return {&m_Context.GetTypeRegistry(), &m_Context.GetActorTypeCatalog()};
    }

    SceneObjectId EditorSceneDocument::Impl::Selection() const noexcept
    {
        // Selection is read-only. A pending mutation may reject writable
        // access, but it must not hide the primary actor from the outliner.
        const auto& world = m_Context.GetWorld();
        const auto* actor = world.ResolveActor(m_Context.GetSelection().GetSelectedActor());
        return actor ? actor->GetSceneObjectId() : SceneObjectId{};
    }

    void EditorSceneDocument::Impl::RestoreSelection(Id id) noexcept
    {
        auto& selection = m_Context.GetSelection();
        const auto found = m_Context.GetWorld().GetSceneObjectRegistry().ResolveActor(id);
        if (found.IsResolved())
            selection.SetSelectedActor(found.m_Actor->GetHandle());
        else
            selection.Clear();
    }

    std::vector<SceneObjectId> EditorSceneDocument::Impl::AdditionalSelection() const
    {
        std::vector<Id> result;
        const auto& world = m_Context.GetWorld();
        const auto selected = m_Context.GetSelection().GetAdditionalActors();
        result.reserve(selected.size());
        for (auto handle : selected)
            if (const auto* actor = world.ResolveActor(handle))
                result.push_back(actor->GetSceneObjectId());
        return result;
    }

    void EditorSceneDocument::Impl::RestoreSelection(Id primary, std::span<const Id> additional,
                                                      std::vector<Ant::Scene::ActorHandle> handles) noexcept
    {
        if (additional.empty())
        {
            RestoreSelection(primary);
            return;
        }
        const auto& objects = m_Context.GetWorld().GetSceneObjectRegistry();
        const auto actor = objects.ResolveActor(primary);
        for (const auto id : additional)
            if (const auto found = objects.ResolveActor(id); found.IsResolved())
                handles.push_back(found.m_Actor->GetHandle());
        m_Context.GetSelection().SetSelectedActors(
            actor.IsResolved() ? actor.m_Actor->GetHandle() : Ant::Scene::ActorHandle{}, std::move(handles));
    }

    void EditorSceneDocument::Impl::ClearHistory() noexcept
    {
        m_History.clear();
        m_HistoryBytes = 0;
        m_Cursor = 0;
    }

    SceneCaptureResult EditorSceneDocument::Impl::CaptureWithPrefabInstances() const
    {
        auto captured = CaptureSceneDocument(m_Context.GetWorld(), m_SceneId, Services());
        const auto* snapshot = Snapshot();
        if (!captured || !snapshot) return captured;
        std::unordered_map<Id,std::string_view> folders;
        for (const auto& actor:snapshot->m_Actors)
            if (!actor.m_EditorFolder.empty()) folders.emplace(actor.m_Id,actor.m_EditorFolder);
        if (snapshot->m_PrefabInstances.empty() && snapshot->m_LegacyGameplayBindingDigest.empty() &&
            folders.empty() && snapshot->m_EditorFolders.empty()) return captured;
        Document draft = captured.GetValue().GetDocument();
        for(auto& actor:draft.m_Actors)
            if(const auto it=folders.find(actor.m_Id);it!=folders.end()) actor.m_EditorFolder=it->second;
        draft.m_EditorFolders = snapshot->m_EditorFolders;
        draft.m_PrefabInstances = snapshot->m_PrefabInstances;
        draft.m_LegacyGameplayBindingDigest = snapshot->m_LegacyGameplayBindingDigest;
        return ValidateSceneDocument(std::move(draft), Services());
    }

    void EditorSceneDocument::Impl::ResetCleanFields() noexcept
    {
        m_CleanTransforms.clear();
        m_CleanManagedScalars.clear();
        m_CleanPaths.clear();
        m_CleanPalette.reset();
        m_TracksCleanProperties = false;
    }

    bool EditorSceneDocument::Impl::Dirty() const
    {
        if (m_SceneId.IsZero())
            return false;
        if (m_StorageUncertain || !m_CleanDigest)
            return true;
        const auto& world = m_Context.GetWorld();
        if (m_WorldRevision == world.GetMutationRevision())
        {
            if (m_ImageInvalid)
            {
                if (m_TracksCleanProperties)
                    return !m_CleanTransforms.empty() || !m_CleanManagedScalars.empty() ||
                           !m_CleanPaths.empty() || m_CleanPalette.has_value();
                return m_ContentVersion != m_CleanVersion ||
                    (m_Group && (m_Group->m_HasGenericEdit || !m_Group->m_Transforms.empty()));
            }
            return m_ImageDigest != *m_CleanDigest;
        }
        auto captured = CaptureWithPrefabInstances();
        if (!captured)
            return true;
        auto bytes = WriteSceneDocument(captured.GetValue());
        return !bytes || Ant::IO::AtomicFileWriter::ComputeFingerprint(bytes.GetValue()) != *m_CleanDigest;
    }

    Ant::Status EditorSceneDocument::Impl::SyncExternalChanges()
    {
        if (m_SceneId.IsZero())
            return Ant::Status::Failure("no scene document is open");
        auto& world = m_Context.GetWorld();
        if (m_WorldRevision == world.GetMutationRevision())
            return Ant::Status::Success();
        const auto image = EnsureImage();
        if (!image)
            return image;
        auto captured = CaptureWithPrefabInstances();
        if (!captured)
            return Ant::Status::Failure(DescribeSceneFailure(captured.GetError()));
        auto encoded = WriteSceneDocument(captured.GetValue());
        if (!encoded)
            return Ant::Status::Failure(DescribeSceneFailure(encoded.GetError()));
        if (encoded.GetValue() != m_Image)
        {
            if (m_Group)
                return Ant::Status::Failure("the World changed outside the active transaction");
            const auto valid = ValidatePrefabAssets(captured.GetValue().GetDocument());
            if (!valid)
                return valid;
            ClearHistory();
            AcceptImage(encoded.GetValue(), captured.GetValue().GetDocumentSnapshot());
            m_ContentVersion = ++m_NextContentVersion;
        }
        m_WorldRevision = world.GetMutationRevision();
        return Ant::Status::Success();
    }

    void EditorSceneDocument::Impl::AcceptImage(std::string& bytes,
                                                Ant::SharedPtr<const Document> snapshot) noexcept
    {
        m_Image.swap(bytes);
        m_ImageDigest = Ant::IO::AtomicFileWriter::ComputeFingerprint(m_Image);
        m_Snapshot = std::move(snapshot);
        m_Working.reset();
        m_Index.reset();
        ResetCleanFields();
        m_ImageInvalid = false;
    }

    std::size_t EditorSceneDocument::Impl::Change::Cost() const noexcept
    {
        std::size_t asset = 0;
        if (m_Prefab)
            asset = (m_Prefab->m_Before ? m_Prefab->m_Before->capacity() : 0) + m_Prefab->m_After.capacity() +
                    m_Prefab->m_Asset.GetPath().capacity() +
                    m_Prefab->m_Path.native().capacity() * sizeof(std::filesystem::path::value_type);
        const auto extra = [](const Ant::Reflection::PropertyValue& value) {
            return value.GetType() == Ant::Reflection::PropertyValueType::String ? value.AsString().capacity() : 0;
        };
        const auto scalar = m_ManagedScalar
            ? sizeof(ManagedScalarPatch) + extra(m_ManagedScalar->m_Before) + extra(m_ManagedScalar->m_After) : 0;
        return sizeof(Change) + scalar + m_Removed.capacity() + m_Inserted.capacity() + m_Description.capacity() +
               m_Property.m_Name.capacity() + asset + (m_Actor ? m_Actor->m_Bytes : 0) + (m_Append ? m_Append->m_Bytes : 0) +
               (m_Folders ? m_Folders->m_Bytes : 0) +
               m_Transforms.capacity() * sizeof(TransformPatch) +
               (m_AdditionalBefore.capacity() + m_AdditionalAfter.capacity()) * sizeof(Id);
    }

    Ant::SharedPtr<const EditorSceneDocument::Impl::Document> EditorSceneDocument::Impl::LoadedSavepoint() const
    {
        const auto* root=m_Ledger.GetScene();
        if(!root || m_StorageUncertain || m_LegacyGameplayUpgradePending || !m_DiskDigest ||
           !m_CleanDigest || m_Path.empty() || m_DiskRegistryRevision!=m_Context.GetAssetRegistry().GetRevision())
            return {};
        const auto& assets=m_Context.GetAssetManager();
        auto source=assets.ResolveSceneDocument(root->m_Handle);
        if(!source || source->m_SceneId!=m_SceneId || !source->m_PrefabInstances.empty() ||
           !std::ranges::all_of(m_Ledger.GetDependencies(),[&](const auto& row){return assets.IsLoaded(row.m_Handle);}))
            return {};
        return source;
    }

    namespace
    {
        // The scene dependency extractor visits asset-valued actor and
        // component properties and prefab links. Only reuse the savepoint
        // ledger for an identical, prefab-free layout with identical links.
        bool SameBindings(const SceneDocument& saved,const SceneDocument& candidate)
        {
            if(saved.m_SceneId!=candidate.m_SceneId || saved.m_Actors.size()!=candidate.m_Actors.size() ||
               !candidate.m_PrefabInstances.empty() || candidate.m_ComponentOrder!=saved.m_ComponentOrder ||
               candidate.m_LegacyGameplayBindingDigest!=saved.m_LegacyGameplayBindingDigest)
                return false;
            const auto properties=[](const auto& a,const auto& b){
                if(a.size()!=b.size()) return false;
                for(std::size_t i=0;i<a.size();++i)
                {
                    if(a[i].m_Name!=b[i].m_Name || a[i].m_DeclaredType!=b[i].m_DeclaredType) return false;
                    using Type=Ant::Reflection::PropertyValueType;
                    const auto type=a[i].m_DeclaredType;
                    if(type==Type::AssetReference || type==Type::SceneObjectReference || type==Type::String)
                        if(!a[i].m_Value.IsSemanticallyEqual(b[i].m_Value)) return false;
                }
                return true;
            };
            for(std::size_t i=0;i<saved.m_Actors.size();++i)
            {
                const auto& old=saved.m_Actors[i];
                const auto& next=candidate.m_Actors[i];
                if(old.m_Id!=next.m_Id || old.m_TypeName!=next.m_TypeName ||
                   old.m_RootComponentId!=next.m_RootComponentId || old.m_Components.size()!=next.m_Components.size() ||
                   !properties(old.m_Properties,next.m_Properties)) return false;
                for(std::size_t j=0;j<old.m_Components.size();++j)
                {
                    const auto& a=old.m_Components[j];
                    const auto& b=next.m_Components[j];
                    if(a.m_Id!=b.m_Id || a.m_TypeName!=b.m_TypeName || a.m_OwnerId!=b.m_OwnerId ||
                       a.m_ParentId!=b.m_ParentId || a.m_SiblingOrder!=b.m_SiblingOrder ||
                       !properties(a.m_Properties,b.m_Properties)) return false;
                }
            }
            return true;
        }
    }

    Ant::Status EditorSceneDocument::Impl::ApplyToWorld(Validated&& validated,
                                                        std::string_view bytes,
                                                        const PropertyTarget& field,
                                                        const PrefabChange* prefab, bool undo)
    {
        // Common scalar/transform edits preserve unrelated objects, component instances and GPU
        // bindings. References and structural edits stage a complete dependency-resolved World
        // before publication.
        const auto prefabs = ValidatePrefabAssets(validated.GetDocument(), prefab, undo);
        if (!prefabs)
            return prefabs;
        if (field.m_Id.IsValid())
        {
            auto& world = m_Context.GetWorld();
            const auto& objects = world.GetSceneObjectRegistry();
            const auto actor =
                objects.ResolveActor(field.m_Id, Ant::Reflection::TypeId::For<Ant::Scene::Actor>());
            const auto component = objects.ResolveComponent(
                field.m_Id, {}, Ant::Reflection::TypeId::For<Ant::Scene::ActorComponent>());
            void* object = nullptr;
            Ant::Reflection::TypeId typeId;
            if (actor.IsResolved())
            {
                object = world.ResolveActor(actor.m_Actor->GetHandle());
                typeId = actor.m_ReflectedType;
            }
            else if (component.IsResolved() && component.m_Component->GetOwner())
            {
                object = world.ResolveComponent(component.m_Component->GetOwner()->GetHandle(),
                                                component.m_Component->GetHandle());
                typeId = component.m_ReflectedType;
            }
            const auto& registry = m_Context.GetTypeRegistry();
            const auto* type = registry.FindType(typeId);
            const auto* property =
                type ? type->FindPropertyRecursive(registry, field.m_Name) : nullptr;
            if (object && property &&
                property->GetTransactionPolicy() ==
                    Ant::Reflection::PropertyTransactionPolicy::AutomaticValue &&
                property->GetValueType() != Ant::Reflection::PropertyValueType::AssetReference &&
                property->GetValueType() !=
                    Ant::Reflection::PropertyValueType::SceneObjectReference)
            {
                const auto& draft = validated.GetDocument();
                const std::vector<ScenePropertyRecord>* rows = nullptr;
                for (const auto& entry : draft.m_Actors)
                {
                    if (entry.m_Id == field.m_Id)
                        rows = &entry.m_Properties;
                    else
                        for (const auto& part : entry.m_Components)
                            if (part.m_Id == field.m_Id)
                            {
                                rows = &part.m_Properties;
                                break;
                            }
                    if (rows)
                        break;
                }
                if (!rows)
                    return Ant::Status::Failure("property owner has changed");
                for (const auto& record : *rows)
                {
                    if (record.m_Name != field.m_Name)
                        continue;
                    const auto checked = property->ValidateValue(object, record.m_Value);
                    if (!checked.m_bSuccess)
                        return Ant::Status::Failure(checked.m_Message);
                    const auto result = property->SetValue(object, record.m_Value);
                    if (result.m_bSuccess)
                        m_WorldRevision = world.GetMutationRevision();
                    return result.m_bSuccess ? Ant::Status::Success()
                                             : Ant::Status::Failure(result.m_Message);
                }
                return Ant::Status::Failure("property disappeared from the authored object");
            }
        }
        if(!prefab)
        {
            if(auto saved=LoadedSavepoint();saved && SameBindings(*saved,validated.GetDocument()))
            {
                // Instantiation and resolved validation are still required.
                // Keep the original acquisition ledger alive across value
                // edits instead of replacing it with a pathless ledger.
                auto& world=m_Context.GetWorld();
                const auto assetVersion=m_Context.GetAssetManager().GetMutationRevision();
                const auto worldVersion=world.GetMutationRevision();
                auto prepared=PrepareSceneInWorld(std::move(validated),Services(),m_Ledger.GetDependencies(),world);
                if(!prepared) return Ant::Status::Failure(prepared.GetError());
                if(m_Context.GetAssetRegistry().GetRevision()!=m_DiskRegistryRevision ||
                   m_Context.GetAssetManager().GetMutationRevision()!=assetVersion || world.GetMutationRevision()!=worldVersion)
                    return Ant::Status::Failure("the scene or its assets changed during preparation");
                const auto published=world.CommitPreparedReplacement(std::move(prepared.GetValue()));
                if(!published.m_bPublished) return Ant::Status::Failure("could not publish the edited scene");
                m_WorldRevision=published.m_bAuthoredMutationDuringActivation?0:published.m_PublishedMutationRevision;
                m_Timing.m_ReusedDependencies=true;
                return Ant::Status::Success();
            }
        }

        Ant::Asset::PrefabContentUpdateRequest update;
        if (prefab)
            update = {&m_Context.GetAssetRegistry(), prefab->m_Asset,
                      SceneBytes(undo ? *prefab->m_Before : prefab->m_After)};
        auto pending =
            SceneDocumentPublication::Prepare(m_Context, m_Ledger, std::move(validated), bytes,
                SceneAssetPublication::InMemory, nullptr, true, prefab ? &update : nullptr);
        if (!pending)
            return Ant::Status::Failure(pending.GetError());
        // Both publication permits now belong to this command. A failed disk commit
        // disposes them and leaves the active World, Registry and undo cursor intact.
        if (prefab)
        {
            const auto written = WritePrefabChange(*prefab, undo);
            if (!written)
                return written;
        }
        auto published = pending.GetValue().Publish();
        if (published)
            m_WorldRevision = pending.GetValue().GetAuthoredRevision();
        return published;
    }

    void EditorSceneDocument::Impl::MakePatch(Change& change, const std::string& previous,
                                              const std::string& next)
    {
        const std::size_t common = std::min(next.size(), previous.size());
        while (change.m_Offset < common && next[change.m_Offset] == previous[change.m_Offset])
            ++change.m_Offset;
        std::size_t suffix = 0;
        while (suffix < common - change.m_Offset &&
               next[next.size() - 1 - suffix] == previous[previous.size() - 1 - suffix])
            ++suffix;
        change.m_Removed =
            previous.substr(change.m_Offset, previous.size() - change.m_Offset - suffix);
        change.m_Inserted = next.substr(change.m_Offset, next.size() - change.m_Offset - suffix);
    }

    void EditorSceneDocument::Impl::AppendHistory(Ant::UniquePtr<Change> change) noexcept
    {
        change->m_VersionBefore = m_ContentVersion;
        change->m_VersionAfter = ++m_NextContentVersion;
        m_ContentVersion = change->m_VersionAfter;
        while (m_History.size() > m_Cursor)
        {
            m_HistoryBytes -= m_History.back()->Cost();
            m_History.pop_back();
        }
        m_HistoryBytes += change->Cost();
        m_History.push_back(std::move(change));
        while (m_History.size() > MaxChanges || m_HistoryBytes > MaxHistoryBytes)
        {
            m_HistoryBytes -= m_History.front()->Cost();
            m_History.erase(m_History.begin());
        }
        m_Cursor = m_History.size();
    }

    Ant::Status EditorSceneDocument::Impl::Apply(const Edit& edit, PropertyTarget property,
                                                std::optional<PrefabChange> prefab,
                                                const std::vector<Id>* groupSelection, EditTarget target,
                                                std::string_view description, EditorEditTiming initialTiming)
    {
        m_Timing = initialTiming;
        if(m_Group && m_Group->m_GestureSelectionRevision)
            return Ant::Status::Failure("finish the interactive transform before editing the scene");
        if (prefab && prefab->m_Before && m_Group)
            return Ant::Status::Failure("finish the scene transaction before changing a prefab asset");
        const auto synced = SyncExternalChanges();
        if (!synced)
            return synced;
        // Append-only edits do not need a serialized before image unless they
        // introduce dependencies, references or other document-level changes.
        const bool append = target == EditTarget::AppendActors && !m_Group;
        const bool folders=target==EditTarget::Folders && !m_Group && !prefab;
        if (!append && !folders)
            if (const auto image = EnsureImage(); !image) return image;
        Document draft;
        {
            EditTimer timer(m_Timing.m_DocumentCopyMs);
            draft = *Snapshot();
        }
        const Id before = Selection();
        Id after = before;
        const auto changed = edit(draft, after);
        if (!changed)
            return changed;
        auto validated = [&] {
            EditTimer timer(m_Timing.m_ValidationMs);
            return ValidateSceneDocument(std::move(draft), Services());
        }();
        if (!validated)
            return Ant::Status::Failure(DescribeSceneFailure(validated.GetError()));
        if(folders) return RecordFolders(validated.GetValue().GetDocument(),description);
        if (append)
        {
            if (auto fast = TryAppend(validated.GetValue().GetDocument(), after, groupSelection, description))
                return *fast;
            if (const auto image = EnsureImage(); !image) return image;
        }
        auto written = WriteSceneDocument(validated.GetValue());
        if (!written)
            return Ant::Status::Failure(DescribeSceneFailure(written.GetError()));
        auto& next = written.GetValue();
        auto nextSnapshot = validated.GetValue().GetDocumentSnapshot();
        if (next == m_Image && !prefab)
        {
            if (!groupSelection || groupSelection->empty()) RestoreSelection(after);
            return Ant::Status::Success();
        }

        auto change = Ant::MakeUnique<Change>();
        MakePatch(*change, m_Group ? m_Group->m_Start : m_Image, next);
        change->m_SelectionBefore = before;
        change->m_SelectionAfter = after;
        std::vector<Ant::Scene::ActorHandle> selectionHandles;
        if (groupSelection)
        {
            change->m_AdditionalBefore = AdditionalSelection();
            if (!groupSelection->empty())
                change->m_AdditionalAfter.assign(groupSelection->begin(), groupSelection->end() - 1);
            selectionHandles.reserve(change->m_AdditionalAfter.size());
        }
        change->m_Property = std::move(property);
        change->m_bFoldersOnly = target==EditTarget::Folders;
        change->m_Description=description;
        if(change->m_Description.empty())
        {
            const auto previous=Snapshot()->m_Actors.size();
            const auto count=nextSnapshot->m_Actors.size();
            if (count!=previous)
                change->m_Description=count>previous ?
                    (count-previous==1?"Add actor":"Add "+std::to_string(count-previous)+" actors") :
                    (previous-count==1?"Delete actor":"Delete "+std::to_string(previous-count)+" actors");
            else if (const auto size=Snapshot()->m_ComponentOrder.size();size!=nextSnapshot->m_ComponentOrder.size())
                change->m_Description=size<nextSnapshot->m_ComponentOrder.size()?"Add component":"Remove component";
        }
        const bool writesAsset = prefab && prefab->m_Before.has_value();
        if (writesAsset)
            change->m_Prefab = std::move(prefab);
        if (change->Cost() > MaxHistoryBytes)
            return Ant::Status::Failure("the change exceeds the document undo memory budget");
        const auto result = [&] {
            EditTimer timer(m_Timing.m_WorldPublicationMs);
            // The validated scene image owns editor-only organization. A
            // folder edit cannot require replacing live actors or components.
            if (change->m_bFoldersOnly) return Ant::Status::Success();
            return ApplyToWorld(std::move(validated.GetValue()), next, change->m_Property,
                writesAsset ? &*change->m_Prefab : prefab ? &*prefab : nullptr);
        }();
        if (!result)
            return result;

        if (m_Group)
        {
            m_Group->m_HasGenericEdit = true;
            m_Group->m_Transforms.clear();
        }
        if (!m_Group && (writesAsset || next != m_Image))
            AppendHistory(std::move(change));
        AcceptImage(next, std::move(nextSnapshot));
        if (target==EditTarget::Folders) ++m_FolderRevision;
        if (groupSelection && !groupSelection->empty())
            RestoreSelection(after, std::span(*groupSelection).first(groupSelection->size() - 1),
                             std::move(selectionHandles));
        else
            RestoreSelection(after);
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::Impl::Replay(bool redo)
    {
        m_Timing = {};
        if (m_Group)
            return Ant::Status::Failure("finish the active transaction first");
        const auto synced = SyncExternalChanges();
        if (!synced)
            return synced;
        if (redo ? m_Cursor == m_History.size() : m_Cursor == 0)
            return Ant::Status::Failure(redo ? "nothing to redo" : "nothing to undo");
        auto& change = *m_History[redo ? m_Cursor : m_Cursor - 1];
        if (!change.m_Transforms.empty() || change.m_ManagedScalar)
        {
            const auto applied = change.m_ManagedScalar ? ApplyManagedScalar(*change.m_ManagedScalar, redo, false)
                                                       : ApplyTransformPatch(change.m_Transforms, redo);
            if (!applied)
                return applied;
            m_Cursor = redo ? m_Cursor + 1 : m_Cursor - 1;
            m_ContentVersion = redo ? change.m_VersionAfter : change.m_VersionBefore;
            const auto selected = redo ? change.m_SelectionAfter : change.m_SelectionBefore;
            if (Selection() != selected)
                RestoreSelection(selected);
            return Ant::Status::Success();
        }
        if(change.m_Folders)
        {
            const auto& additional=redo?change.m_AdditionalAfter:change.m_AdditionalBefore;
            std::vector<Ant::Scene::ActorHandle> handles;
            handles.reserve(additional.size());
            if(auto status=ApplyFolders(*change.m_Folders,redo);!status) return status;
            m_Cursor=redo?m_Cursor+1:m_Cursor-1;
            m_ContentVersion=redo?change.m_VersionAfter:change.m_VersionBefore;
            RestoreSelection(redo?change.m_SelectionAfter:change.m_SelectionBefore,additional,std::move(handles));
            return Ant::Status::Success();
        }
        if (change.m_Append)
        {
            if (const auto status = ApplyAppend(change, redo); !status) return status;
            m_Cursor = redo ? m_Cursor + 1 : m_Cursor - 1;
            m_ContentVersion = redo ? change.m_VersionAfter : change.m_VersionBefore;
            return Ant::Status::Success();
        }
        if (change.m_Actor)
        {
            const auto source = ValidateActorPatchSource(*change.m_Actor);
            if (!source)
                return source;
            const auto applied = ApplyActorPatch(*change.m_Actor, redo == change.m_Actor->m_Insert);
            if (!applied)
                return applied;
            m_Cursor = redo ? m_Cursor + 1 : m_Cursor - 1;
            m_ContentVersion = redo ? change.m_VersionAfter : change.m_VersionBefore;
            RestoreSelection(redo ? change.m_SelectionAfter : change.m_SelectionBefore);
            return Ant::Status::Success();
        }
        const auto image = EnsureImage();
        if (!image)
            return image;
        const auto& expected = redo ? change.m_Removed : change.m_Inserted;
        const auto& replacement = redo ? change.m_Inserted : change.m_Removed;
        if (change.m_Offset > m_Image.size() ||
            m_Image.compare(change.m_Offset, expected.size(), expected) != 0)
            return Ant::Status::Failure("document content diverged from the transaction history");
        std::string candidate = m_Image;
        candidate.replace(change.m_Offset, expected.size(), replacement);
        auto validated = [&] {
            EditTimer timer(m_Timing.m_ValidationMs);
            const auto targetVersion=redo?change.m_VersionAfter:change.m_VersionBefore;
            if(!change.m_Prefab && targetVersion==m_CleanVersion)
            {
                if(auto saved=LoadedSavepoint())
                {
                    auto checked=ValidateSceneDocument(Document(*saved),Services());
                    if(checked)
                    {
                        auto bytes=WriteSceneDocument(checked.GetValue());
                        if(bytes && bytes.GetValue()==candidate)
                        {
                            m_Timing.m_ReusedSavepoint=true;
                            return checked;
                        }
                    }
                }
            }
            return ParseMigrateValidateSceneDocument(SceneBytes(candidate), Services());
        }();
        if (!validated)
            return Ant::Status::Failure(DescribeSceneFailure(validated.GetError()));
        auto snapshot = validated.GetValue().GetDocumentSnapshot();
        const auto& additional = redo ? change.m_AdditionalAfter : change.m_AdditionalBefore;
        std::vector<Ant::Scene::ActorHandle> selectionHandles;
        selectionHandles.reserve(additional.size());
        EditTimer publish(m_Timing.m_WorldPublicationMs);
        auto result = change.m_bFoldersOnly ? Ant::Status::Success() :
            ApplyToWorld(std::move(validated.GetValue()), candidate, change.m_Property,
            change.m_Prefab ? &*change.m_Prefab : nullptr, !redo);
        if (!result)
            return result;
        m_Cursor = redo ? m_Cursor + 1 : m_Cursor - 1;
        m_ContentVersion = redo ? change.m_VersionAfter : change.m_VersionBefore;
        AcceptImage(candidate, std::move(snapshot));
        if (change.m_bFoldersOnly) ++m_FolderRevision;
        RestoreSelection(redo ? change.m_SelectionAfter : change.m_SelectionBefore, additional,
                         std::move(selectionHandles));
        return Ant::Status::Success();
    }
} // namespace Ant::Editor
