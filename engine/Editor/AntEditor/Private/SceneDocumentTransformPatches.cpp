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
            return PropertyValue::FromTransform(lhs).IsSemanticallyEqual(PropertyValue::FromTransform(rhs));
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
        if (edits.empty())
            return Ant::Status::Failure("no objects were provided for the transform edit");
        const auto synced = SyncExternalChanges();
        if (!synced)
            return synced;
        RebuildIndex();
        auto change = Ant::MakeUnique<Change>();
        change->m_Transforms.reserve(edits.size());
        change->m_SelectionBefore = change->m_SelectionAfter = Selection();
        const auto& types = *Services().m_TypeRegistry;
        const auto* sceneType = types.FindType("SceneComponent");
        const auto* nativeField = sceneType ? sceneType->FindProperty(RelativeTransform) : nullptr;
        const auto& doc = *Snapshot();
        std::unordered_set<Id> seen;
        seen.reserve(edits.size());
        bool native = nativeField != nullptr;
        {
            EditTimer timer(m_Timing.m_ValidationMs);
            for (const auto& edit : edits)
            {
                Id component = edit.m_Actor;
                if (!componentIds)
                {
                    const auto actor = m_Index->m_Actors.find(edit.m_Actor);
                    if (actor == m_Index->m_Actors.end())
                        return Ant::Status::Failure("Actor to transform was not found");
                    component = doc.m_Actors[actor->second].m_RootComponentId;
                }
                const auto row = m_Index->m_ComponentRows.find(component);
                if (row == m_Index->m_ComponentRows.end())
                    return Ant::Status::Failure("Actor has no root SceneComponent or transform target is missing");
                if (!seen.insert(component).second)
                    return Ant::Status::Failure("each transform must address a distinct component");
                const auto& part = doc.m_Actors[row->second.first].m_Components[row->second.second];
                const auto* before = TransformField(part);
                if (!before)
                    return Ant::Status::Failure("RelativeTransform is absent from the authored SceneComponent");
                const auto* type = types.FindType(part.m_TypeName);
                native &= type && type->FindPropertyRecursive(types, RelativeTransform) == nativeField;
                change->m_Transforms.push_back({component, before->AsTransform(), edit.m_Transform});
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
        const auto applied = ApplyTransformPatch(change->m_Transforms, true, true);
        if (!applied)
            return applied;
        std::erase_if(change->m_Transforms, IsNoOp<TransformPatch>);
        if (!m_Group && !change->m_Transforms.empty())
            AppendHistory(std::move(change));
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::Impl::ApplyTransformPatch(
        std::span<TransformPatch> patches, bool redo, bool prepareEdit, bool cancel)
    {
        RebuildIndex();
        auto& document = WorkingDocument();
        struct StagedPrefab
        {
            SceneActorRecord m_Actor;
            PrefabInstance m_Instance;
            const PropertyPrefabSource* m_Source;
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
        fields.reserve(patches.size());
        {
            EditTimer timer(m_Timing.m_ValidationMs);
            for (auto& patch : patches)
            {
                const auto component = m_Index->m_ComponentRows.find(patch.m_Component);
                if (component == m_Index->m_ComponentRows.end())
                    return Ant::Status::Failure("the transform component diverged from the transaction history");
                const auto [actorAt, componentAt] = component->second;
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
                if (const auto prefab = m_Index->m_Instances.find(actor.m_Id);
                    prefab != m_Index->m_Instances.end() &&
                    !document.m_PrefabInstances[prefab->second].m_LocalComponents.contains(patch.m_Component))
                {
                    const auto& instance = document.m_PrefabInstances[prefab->second];
                    auto staged = prefabs.find(prefab->second);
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
                        staged = prefabs.emplace(prefab->second, StagedPrefab{actor, instance, source}).first;
                    }
                    auto& candidate = staged->second;
                    const PrefabOverride key{FindTemplateObject(instance, patch.m_Component), RelativeTransform};
                    auto* candidateField = TransformField(candidate.m_Actor.m_Components[componentAt]);
                    if (!key.m_TemplateObject.IsValid() || !candidateField)
                        return Ant::Status::Failure("the transform component is absent from its prefab mapping");
                    *candidateField = value;
                    const bool overridden = instance.m_Overrides.contains(key);
                    if (prepareEdit)
                    {
                        patch.m_OverrideBefore = overridden;
                        const auto reconciled = ReconcilePrefabOverride(candidate.m_Actor, candidate.m_Instance,
                            candidate.m_Source->m_Document, patch.m_Component, RelativeTransform);
                        if (!reconciled)
                            return reconciled;
                        patch.m_OverrideAfter = candidate.m_Instance.m_Overrides.contains(key);
                        value = *candidateField;
                        patch.m_After = value.AsTransform();
                    }
                    else
                    {
                        if (overridden != (redo ? patch.m_OverrideBefore : patch.m_OverrideAfter))
                            return Ant::Status::Failure("the prefab override diverged from the transaction history");
                        if (redo ? patch.m_OverrideAfter : patch.m_OverrideBefore)
                            candidate.m_Instance.m_Overrides.insert(key);
                        else
                            candidate.m_Instance.m_Overrides.erase(key);
                    }
                }
                else if (patch.m_OverrideBefore || patch.m_OverrideAfter)
                    return Ant::Status::Failure("the transform prefab diverged from the transaction history");

                if (!IsNoOp(patch))
                {
                    if (!SameTransform(value.AsTransform(), expected))
                        worldEdits.push_back({patch.m_Component, expected, value.AsTransform()});
                    fields.push_back({field, std::move(value)});
                }
            }
            for (const auto& [index, candidate] : prefabs)
            {
                if (!candidate.m_Source)
                    continue;
                const auto valid = ValidatePrefabMapping(candidate.m_Actor, candidate.m_Instance,
                                                          candidate.m_Source->m_Document);
                if (!valid)
                    return valid;
            }
        }
        if (fields.empty())
            return Ant::Status::Success();

        std::vector<TransformPatch> group;
        const bool mergeGroup = prepareEdit && m_Group && !m_Group->m_HasGenericEdit;
        if (mergeGroup)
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
        if (mergeGroup && Change{}.Cost() + group.capacity() * sizeof(TransformPatch) > MaxHistoryBytes)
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
            m_CleanTransforms.reserve(m_CleanTransforms.size() + newBaselines.size());
        }

        EditTimer timer(m_Timing.m_WorldPublicationMs);
        auto& world = m_Context.GetWorld();
        const auto applied = world.ApplyRelativeTransforms(m_WorldRevision, worldEdits);
        if (!applied)
            return applied;
        for (auto& field : fields)
            *field.m_Field = std::move(field.m_Value);
        for (auto& [index, candidate] : prefabs)
            document.m_PrefabInstances[index].m_Overrides.swap(candidate.m_Instance.m_Overrides);
        if (mergeGroup)
            m_Group->m_Transforms.swap(group);
        if (trackClean)
        {
            m_CleanTransforms.merge(newBaselines);
            for (const auto id : reverted)
                m_CleanTransforms.erase(id);
            m_TracksCleanProperties = true;
        }
        m_ImageInvalid = true;
        m_Timing.m_AffectedObjects = fields.size();
        m_WorldRevision = world.GetMutationRevision();
        return Ant::Status::Success();
    }
} // namespace Ant::Editor
