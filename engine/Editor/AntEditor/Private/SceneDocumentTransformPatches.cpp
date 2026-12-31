#include "EditorSceneDocumentImpl.h"

#include "TypeRegistry.h"
#include "World.h"

#include <algorithm>
#include <unordered_set>

namespace Ant::Editor
{
    namespace
    {
        using Ant::Reflection::PropertyValue;
        using Ant::Reflection::PropertyValueType;
        using namespace Ant::Serialization;

        const std::string RelativeTransform = "RelativeTransform";

        bool SameTransform(const Ant::Math::Transform& lhs, const Ant::Math::Transform& rhs)
        {
            return lhs.HasSameMatrix(rhs);
        }

        template <class Component> auto* TransformField(Component& component)
        {
            const auto property = std::ranges::find(component.m_Properties, RelativeTransform,
                                                     &ScenePropertyRecord::m_Name);
            return property != component.m_Properties.end() &&
                   property->m_DeclaredType == PropertyValueType::Transform
                ? &property->m_Value : nullptr;
        }

        bool IsNoOp(const auto& patch)
        {
            return patch.m_OverrideBefore == patch.m_OverrideAfter &&
                   SameTransform(patch.m_Before, patch.m_After);
        }
    }

    Ant::Status EditorSceneDocument::Impl::EditTransforms(
        std::span<const EditorActorTransform> edits, bool componentIds)
    {
        m_Timing = {};
        if(m_Group && m_Group->m_GestureSelectionRevision)
            return Ant::Status::Failure("finish the interactive transform before changing authored transforms");
        if (edits.empty())
            return Ant::Status::Failure("no objects were provided for the transform edit");
        const auto synced = SyncExternalChanges();
        if (!synced)
            return synced;
        RebuildIndex();
        auto change = Ant::MakeUnique<Change>();
        change->m_Transforms.reserve(edits.size());
        if(m_Context.IsSimulating()) change->m_Description="Keep simulated transforms";
        change->m_SelectionBefore = change->m_SelectionAfter = Selection();
        const auto& types = *Services().m_TypeRegistry;
        const auto* sceneType = types.FindType("SceneComponent");
        const auto* nativeField = sceneType ? sceneType->FindProperty(RelativeTransform) : nullptr;
        const auto& doc = *Snapshot();
        std::unordered_set<Id> seen;
        const bool dense = !componentIds && edits.size() >= doc.m_Actors.size()/8;
        std::vector<bool> edited;
        if(dense) edited.resize(doc.m_Actors.size());
        else seen.reserve(edits.size());
        std::string_view lastNative;
        bool native = nativeField != nullptr;
        {
            EditTimer timer(m_Timing.m_ValidationMs);
            EditTimer resolve(m_Timing.m_ResolveTargetsMs);
            std::size_t nextActor=0;
            for (const auto& edit : edits)
            {
                std::size_t actorAt, partAt;
                if (!componentIds)
                {
                    // The primary precedes the rest of an authored-order
                    // selection. A mismatched hint is never an identity test.
                    actorAt=nextActor;
                    if(actorAt>=doc.m_Actors.size() || doc.m_Actors[actorAt].m_Id!=edit.m_Actor)
                    {
                        const auto actor=m_Index->m_Actors.find(edit.m_Actor);
                        if(actor==m_Index->m_Actors.end())
                            return Ant::Status::Failure("Actor to transform was not found");
                        actorAt=actor->second;
                    }
                    nextActor=actorAt+1<doc.m_Actors.size()?actorAt+1:0;
                    partAt=m_Index->m_RootRows[actorAt];
                    if(partAt>=doc.m_Actors[actorAt].m_Components.size())
                        return Ant::Status::Failure("Actor has no root SceneComponent");
                }
                else
                {
                    const auto row = m_Index->m_ComponentRows.find(edit.m_Actor);
                    if (row == m_Index->m_ComponentRows.end())
                        return Ant::Status::Failure("transform target is missing");
                    actorAt=row->second.first;
                    partAt=row->second.second;
                }
                const auto& part = doc.m_Actors[actorAt].m_Components[partAt];
                const auto component=part.m_Id;
                if (dense ? edited[actorAt] : !seen.insert(component).second)
                    return Ant::Status::Failure("each transform must address a distinct component");
                if(dense) edited[actorAt]=true;
                const auto* before = TransformField(part);
                if (!before)
                    return Ant::Status::Failure("RelativeTransform is absent from the authored SceneComponent");
                if(native && (lastNative.empty() || lastNative!=part.m_TypeName))
                {
                    const auto* type=types.FindType(part.m_TypeName);
                    native=type && type->FindPropertyRecursive(types,RelativeTransform)==nativeField;
                    lastNative=part.m_TypeName;
                }
                change->m_Transforms.push_back({component,before->AsTransform(),edit.m_Transform,false,false,actorAt,partAt});
            }
        }
        if (!native)
        {
            // Let custom reflected transform properties retain their normal validation and setter.
            return Apply([&](Document& draft, Id&) {
                for (const auto& patch : change->m_Transforms)
                {
                    bool changed = false;
                    const auto written = SceneEdits::WriteProperty(draft, Services(), patch.m_Component,
                        RelativeTransform, PropertyValue::FromTransform(patch.m_After), &changed);
                    if (!written)
                        return written;
                    if (changed)
                    {
                        const auto tracked = TrackPrefabProperty(draft, patch.m_Component, RelativeTransform);
                        if (!tracked)
                            return tracked;
                    }
                }
                return Ant::Status::Success();
            }, change->m_Transforms.size() == 1
                 ? PropertyTarget{change->m_Transforms.front().m_Component, RelativeTransform} : PropertyTarget{});
        }

        if (!m_Group && change->Cost() > MaxHistoryBytes)
            return Ant::Status::Failure("the transform edit exceeds the document undo memory budget");
        const auto applied = ApplyTransformPatch(change->m_Transforms, true, true, false, &change->m_Transforms);
        if (!applied)
            return applied;
        std::erase_if(change->m_Transforms, IsNoOp<TransformPatch>);
        if (!m_Group && !change->m_Transforms.empty())
            AppendHistory(std::move(change));
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::Impl::ApplyTransformPatch(
        std::span<TransformPatch> patches, bool redo, bool prepareEdit, bool cancel,
        std::vector<TransformPatch>* owned)
    {
        RebuildIndex();
        auto& document = WorkingDocument();
        struct StagedPrefab
        {
            const SceneActorRecord* m_Actor;
            std::set<PrefabOverride> m_Overrides;
            const PropertyPrefabSource* m_Source;
            PrefabPendingValue m_First{};
            std::vector<PrefabPendingValue> m_Multiple;

            void Add(PrefabPendingValue field)
            {
                if(!m_First.m_Field) {m_First=field;return;}
                if(m_Multiple.empty()) m_Multiple.push_back(m_First);
                m_Multiple.push_back(field);
            }
            [[nodiscard]] std::span<const PrefabPendingValue> Pending() const
            {
                if(!m_Multiple.empty()) return m_Multiple;
                return m_First.m_Field?std::span(&m_First,1):std::span<const PrefabPendingValue>{};
            }
        };
        struct StagedField
        {
            PropertyValue* m_Field;
            PropertyValue m_Value;
        };
        std::map<Ant::Asset::AssetId, PropertyPrefabSource> sources;
        std::unordered_map<std::size_t, StagedPrefab> prefabs;
        std::vector<Ant::Scene::WorldRelativeTransformEdit> worldEdits;
        std::vector<StagedField> fields;
        worldEdits.reserve(patches.size());
        // Each patch appends at most one field. Staged prefab previews point into this fixed storage.
        fields.reserve(patches.size());
        prefabs.reserve(std::min(patches.size(), document.m_PrefabInstances.size()));
        {
            EditTimer timer(m_Timing.m_ValidationMs);
            for (auto& patch : patches)
            {
                auto actorAt=patch.m_ActorRow, componentAt=patch.m_PartRow;
                if(actorAt>=document.m_Actors.size() || componentAt>=document.m_Actors[actorAt].m_Components.size() ||
                    document.m_Actors[actorAt].m_Components[componentAt].m_Id!=patch.m_Component)
                {
                    const auto component=m_Index->m_ComponentRows.find(patch.m_Component);
                    if(component==m_Index->m_ComponentRows.end())
                        return Ant::Status::Failure("the transform component diverged from the transaction history");
                    actorAt=component->second.first;
                    componentAt=component->second.second;
                }
                auto& actor = document.m_Actors[actorAt];
                auto* field = TransformField(actor.m_Components[componentAt]);
                const auto& expected = redo ? patch.m_Before : patch.m_After;
                if (!field || !SameTransform(field->AsTransform(), expected))
                    return Ant::Status::Failure("the authored transform diverged from the transaction history");
                const auto& desired = redo ? patch.m_After : patch.m_Before;
                if (!desired.IsValid() || desired.ToMatrix().ContainsNaN())
                    return Ant::Status::Failure("relative transform must have a finite matrix and normalized rotation");
                if (prepareEdit && SameTransform(patch.m_Before, patch.m_After))
                    continue;

                auto value = PropertyValue::FromTransform(desired);
                StagedPrefab* changedPrefab = nullptr;
                const auto prefab=m_Index->m_PrefabRows[actorAt];
                if(prefab<document.m_PrefabInstances.size() &&
                   !document.m_PrefabInstances[prefab].m_LocalComponents.contains(patch.m_Component))
                {
                    const auto& instance=document.m_PrefabInstances[prefab];
                    if(instance.m_Actor!=actor.m_Id)
                        return Ant::Status::Failure("the prefab owner diverged from the transaction history");
                    auto staged=prefabs.find(prefab);
                    if (staged == prefabs.end())
                    {
                        const PropertyPrefabSource* source = nullptr;
                        if (!cancel)
                        {
                            auto found = sources.find(instance.m_Asset.GetId());
                            if (found == sources.end())
                            {
                                auto read = ReadPrefabForPropertyEdit(instance.m_Asset);
                                if (!read)
                                    return Ant::Status::Failure(read.GetError());
                                found = sources.emplace(instance.m_Asset.GetId(), std::move(read.GetValue())).first;
                            }
                            source = &found->second;
                        }
                        staged = prefabs.emplace(prefab, StagedPrefab{&actor, instance.m_Overrides, source}).first;
                    }
                    auto& candidate = staged->second;
                    const PrefabOverride key{FindTemplateObject(instance, patch.m_Component), RelativeTransform};
                    changedPrefab = &candidate;
                    if (!key.m_TemplateObject.IsValid())
                        return Ant::Status::Failure("the transform component is absent from its prefab mapping");
                    const bool overridden = instance.m_Overrides.contains(key);
                    if (prepareEdit)
                    {
                        patch.m_OverrideBefore = overridden;
                        const auto reconciled = StagePrefabValue(actor, instance,
                            candidate.m_Source->m_Document, patch.m_Component, RelativeTransform, value,
                            candidate.m_Overrides);
                        if (!reconciled)
                            return reconciled;
                        patch.m_OverrideAfter = candidate.m_Overrides.contains(key);
                        patch.m_After = value.AsTransform();
                    }
                    else
                    {
                        if (overridden != (redo ? patch.m_OverrideBefore : patch.m_OverrideAfter))
                            return Ant::Status::Failure("the prefab override diverged from the transaction history");
                        if (redo ? patch.m_OverrideAfter : patch.m_OverrideBefore)
                            candidate.m_Overrides.insert(key);
                        else
                            candidate.m_Overrides.erase(key);
                    }
                }
                else if (patch.m_OverrideBefore || patch.m_OverrideAfter)
                    return Ant::Status::Failure("the transform prefab diverged from the transaction history");

                if (!IsNoOp(patch))
                {
                    if (!SameTransform(value.AsTransform(), expected))
                        worldEdits.push_back({patch.m_Component, expected, value.AsTransform()});
                    fields.push_back({field, std::move(value)});
                    if (changedPrefab)
                        changedPrefab->Add({field, &fields.back().m_Value});
                }
            }
            EditTimer check(m_Timing.m_CheckPrefabsMs);
            for (const auto& [index, candidate] : prefabs)
            {
                if (!candidate.m_Source)
                    continue;
                const auto valid = ValidateStagedPrefabMapping(*candidate.m_Actor, document.m_PrefabInstances[index],
                    candidate.m_Source->m_Document, true, candidate.Pending(), candidate.m_Overrides);
                if (!valid)
                    return valid;
            }
        }
        if (fields.empty())
            return Ant::Status::Success();

        EditTimer history(m_Timing.m_HistoryPreparationMs);
        std::vector<TransformPatch> group;
        const bool mergeGroup = prepareEdit && m_Group && !m_Group->m_HasGenericEdit;
        const bool takeBuffer=mergeGroup && owned && m_Group->m_Transforms.empty() &&
            fields.size()==patches.size() && owned->data()==patches.data();
        if (mergeGroup && !takeBuffer && m_Group->m_Transforms.empty())
        {
            // EditTransforms already checked uniqueness. The first set needs no merge index.
            group.reserve(fields.size());
            for (const auto& patch : patches)
                if (!IsNoOp(patch)) group.push_back(patch);
        }
        else if (mergeGroup && !takeBuffer)
        {
            group = m_Group->m_Transforms;
            std::unordered_map<Id, std::size_t> index;
            index.reserve(group.size() + patches.size());
            for (std::size_t i = 0; i < group.size(); ++i)
                index.emplace(group[i].m_Component, i);
            for (const auto& patch : patches)
            {
                if (IsNoOp(patch))
                    continue;
                const auto [item, inserted] = index.try_emplace(patch.m_Component, group.size());
                if (inserted)
                    group.push_back(patch);
                else
                {
                    group[item->second].m_After = patch.m_After;
                    group[item->second].m_OverrideAfter = patch.m_OverrideAfter;
                }
            }
            std::erase_if(group, IsNoOp<TransformPatch>);
        }
        const auto capacity=takeBuffer?owned->capacity():group.capacity();
        if (mergeGroup && Change{}.Cost() + capacity * sizeof(TransformPatch) > MaxHistoryBytes)
            return Ant::Status::Failure("the transform edit exceeds the document undo memory budget");

        {
            EditTimer timer(m_Timing.m_TemplateReadMs);
            for (const auto& [id, source] : sources)
            {
                const auto bytes = Ant::Asset::ReadAssetSourceFile(source.m_Path);
                if (!bytes || Ant::IO::AtomicFileWriter::ComputeFingerprint(bytes.GetValue()) != source.m_Digest)
                    return Ant::Status::Failure("prefab changed on disk during the transform edit: " + source.m_Path.string());
            }
        }

        // Track exact reversions to the clean savepoint without encoding the scene.
        const bool trackClean = m_TracksCleanProperties || !Dirty();
        std::unordered_map<Id, CleanTransform> newBaselines;
        std::vector<Id> reverted;
        if (trackClean)
        {
            if(m_CleanTransforms.empty()) newBaselines.reserve(fields.size());
            else reverted.reserve(std::min(m_CleanTransforms.size(),fields.size()));
            for (const auto& patch : patches)
            {
                if (IsNoOp(patch))
                    continue;
                const auto previous = m_CleanTransforms.find(patch.m_Component);
                if (previous == m_CleanTransforms.end())
                    newBaselines.emplace(patch.m_Component, CleanTransform{
                        redo ? patch.m_Before : patch.m_After,
                        redo ? patch.m_OverrideBefore : patch.m_OverrideAfter});
                else if (previous->second.m_Override == (redo ? patch.m_OverrideAfter : patch.m_OverrideBefore) &&
                         SameTransform(previous->second.m_Value, redo ? patch.m_After : patch.m_Before))
                    reverted.push_back(patch.m_Component);
            }
            if(!m_CleanTransforms.empty() && !newBaselines.empty())
                m_CleanTransforms.reserve(m_CleanTransforms.size() + newBaselines.size());
        }

        history.Stop();
        EditTimer timer(m_Timing.m_WorldPublicationMs);
        auto& world = m_Context.GetWorld();
        EditTimer publication(m_Timing.m_PublishTransformsMs);
        const auto applied = world.ApplyRelativeTransforms(m_WorldRevision, worldEdits);
        publication.Stop();
        if (!applied)
            return applied;
        for (auto& field : fields)
            *field.m_Field = std::move(field.m_Value);
        for (auto& [index, candidate] : prefabs)
            document.m_PrefabInstances[index].m_Overrides.swap(candidate.m_Overrides);
        if (mergeGroup)
            m_Group->m_Transforms.swap(takeBuffer?*owned:group);
        if (trackClean)
        {
            if(m_CleanTransforms.empty()) m_CleanTransforms.swap(newBaselines);
            else if(!newBaselines.empty()) m_CleanTransforms.merge(newBaselines);
            if(!reverted.empty() && reverted.size()==m_CleanTransforms.size())
                m_CleanTransforms.clear();
            else
                for(const auto id:reverted) m_CleanTransforms.erase(id);
            m_TracksCleanProperties = true;
        }
        m_ImageInvalid = true;
        m_Timing.m_AffectedObjects = fields.size();
        m_WorldRevision = world.GetMutationRevision();
        return Ant::Status::Success();
    }
} // namespace Ant::Editor
