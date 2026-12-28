#include "EditorSceneDocumentImpl.h"

#include "Actor.h"
#include "ManagedComponent.h"
#include "TypeRegistry.h"

#include <algorithm>

namespace Ant::Editor
{
    using namespace Ant::Serialization;
    using Ant::Reflection::PropertyValue;
    using Ant::Reflection::PropertyValueType;

    Ant::Status EditorSceneDocument::Impl::EditManagedScalar(Id slot, const PropertyValue& value)
    {
        m_Timing = {};
        if (auto status = SyncExternalChanges(); !status) return status;
        RebuildIndex();
        const auto found = m_Index->m_ComponentRows.find(slot);
        if (found == m_Index->m_ComponentRows.end()) return Ant::Status::Failure("missing managed field " + slot.ToString());
        const auto [actorRow, componentRow] = found->second;
        const auto& record = Snapshot()->m_Actors[actorRow].m_Components[componentRow];
        const auto field = std::ranges::find(record.m_Properties, "Value", &ScenePropertyRecord::m_Name);
        if (!Ant::Script::IsManagedFieldComponentType(record.m_TypeName) || field == record.m_Properties.end() ||
            field->m_DeclaredType != value.GetType() || value.GetType() == PropertyValueType::SceneObjectReference ||
            value.GetType() == PropertyValueType::AssetReference)
            return Ant::Status::Failure("incompatible scalar for managed field " + slot.ToString());
        if (field->m_Value.IsSemanticallyEqual(value)) return Ant::Status::Success();

        auto change = Ant::MakeUnique<Change>();
        change->m_ManagedScalar = Ant::MakeUnique<ManagedScalarPatch>(ManagedScalarPatch{slot, field->m_Value, value});
        change->m_SelectionBefore = change->m_SelectionAfter = Selection();
        if (change->Cost() > MaxHistoryBytes)
            return Ant::Status::Failure("the field edit exceeds the document undo memory budget");
        if (auto status = ApplyManagedScalar(*change->m_ManagedScalar, true, true); !status) return status;
        AppendHistory(std::move(change));
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::Impl::ApplyManagedScalar(ManagedScalarPatch& patch, bool redo, bool firstEdit)
    {
        RebuildIndex();
        auto& document = WorkingDocument();
        const auto loc = m_Index->m_ComponentRows.find(patch.m_Id);
        if (loc == m_Index->m_ComponentRows.end()) return Ant::Status::Failure("managed field no longer exists");
        const auto [actorAt, partAt] = loc->second;
        const auto& actor = document.m_Actors[actorAt];
        auto& fields = document.m_Actors[actorAt].m_Components[partAt].m_Properties;
        const auto slot = std::ranges::find(fields, "Value", &ScenePropertyRecord::m_Name);
        const auto& expected = redo ? patch.m_Before : patch.m_After;
        auto desired = redo ? patch.m_After : patch.m_Before;
        auto& world = m_Context.GetWorld();
        const auto resolved = world.GetSceneObjectRegistry().ResolveComponent(patch.m_Id, {},
            Ant::Reflection::TypeId::For<Ant::Scene::ActorComponent>());
        if (!resolved.IsResolved() || !resolved.m_Component->GetOwner() || slot == fields.end() ||
            !slot->m_Value.IsSemanticallyEqual(expected) || slot->m_DeclaredType != desired.GetType())
            return Ant::Status::Failure("managed field diverged from its transaction: " + patch.m_Id.ToString());
        auto* live = world.ResolveComponent(resolved.m_Component->GetOwner()->GetHandle(), resolved.m_Component->GetHandle());
        const auto& types = *Services().m_TypeRegistry;
        const auto* type = types.FindType(resolved.m_ReflectedType);
        const auto* property = type ? type->FindPropertyRecursive(types, "Value") : nullptr;
        if (!live || !property) return Ant::Status::Failure("managed field has no reflected Value");
        const auto read = property->GetValue(live);
        if (!read.m_bSuccess || !read.m_Value.IsSemanticallyEqual(expected))
            return Ant::Status::Failure("live managed field changed outside the transaction: " + patch.m_Id.ToString());

        std::optional<PrefabInstance> staged;
        PrefabInstance* instance = nullptr;
        if (const auto pos = m_Index->m_Instances.find(actor.m_Id); pos != m_Index->m_Instances.end() &&
            !document.m_PrefabInstances[pos->second].m_LocalComponents.contains(patch.m_Id))
        {
            instance = &document.m_PrefabInstances[pos->second];
            auto source = ReadPrefabForPropertyEdit(instance->m_Asset);
            if (!source) return Ant::Status::Failure(source.GetError());
            auto candidate = actor;
            staged = *instance;
            auto& rows = candidate.m_Components[partAt].m_Properties;
            auto& candidateValue = std::ranges::find(rows, "Value", &ScenePropertyRecord::m_Name)->m_Value;
            candidateValue = desired;
            const PrefabOverride key{FindTemplateObject(*instance, patch.m_Id), "Value"};
            const bool overridden = instance->m_Overrides.contains(key);
            if (firstEdit)
            {
                patch.m_OverrideBefore = overridden;
                auto status = ReconcilePrefabOverride(candidate, *staged, source.GetValue().m_Document, patch.m_Id, "Value");
                if (!status) return status;
                patch.m_OverrideAfter = staged->m_Overrides.contains(key);
                desired = candidateValue;
                patch.m_After = desired;
            }
            else
            {
                if (overridden != (redo ? patch.m_OverrideBefore : patch.m_OverrideAfter))
                    return Ant::Status::Failure("managed prefab field override diverged from its transaction");
                if (redo ? patch.m_OverrideAfter : patch.m_OverrideBefore) staged->m_Overrides.insert(key);
                else staged->m_Overrides.erase(key);
            }
            auto status = ValidatePrefabMapping(candidate, *staged, source.GetValue().m_Document);
            if (!status) return status;
            auto bytes = Ant::Asset::ReadAssetSourceFile(source.GetValue().m_Path);
            if (!bytes || Ant::IO::AtomicFileWriter::ComputeFingerprint(bytes.GetValue()) != source.GetValue().m_Digest)
                return Ant::Status::Failure("prefab changed during managed field edit: " + source.GetValue().m_Path.string());
        }
        else if (patch.m_OverrideBefore || patch.m_OverrideAfter)
            return Ant::Status::Failure("managed field is no longer mapped to its prefab");

        const bool trackClean = m_TracksCleanProperties || !Dirty();
        const auto original = m_CleanManagedScalars.find(patch.m_Id);
        const bool afterOverride = redo ? patch.m_OverrideAfter : patch.m_OverrideBefore;
        const bool restored = trackClean && original != m_CleanManagedScalars.end() &&
            original->second.first.IsSemanticallyEqual(desired) && original->second.second == afterOverride;
        decltype(m_CleanManagedScalars) baseline;
        if (trackClean && original == m_CleanManagedScalars.end())
            baseline.emplace(patch.m_Id, std::make_pair(expected, redo ? patch.m_OverrideBefore : patch.m_OverrideAfter));

        auto validation = property->ValidateValue(live, desired);
        if (!validation.m_bSuccess) return Ant::Status::Failure(validation.m_Message);
        if (world.GetMutationRevision() != m_WorldRevision)
            return Ant::Status::Failure("world changed during managed field edit");
        auto write = property->SetValue(live, desired);
        if (!write.m_bSuccess) return Ant::Status::Failure(write.m_Message);
        slot->m_Value = std::move(desired);
        if (instance) instance->m_Overrides.swap(staged->m_Overrides);
        if (trackClean)
        {
            m_CleanManagedScalars.merge(baseline);
            if (restored) m_CleanManagedScalars.erase(patch.m_Id);
            m_TracksCleanProperties = true;
        }
        m_WorldRevision = world.GetMutationRevision();
        m_ImageInvalid = true;
        m_Timing.m_AffectedObjects = 1;
        return Ant::Status::Success();
    }
}
