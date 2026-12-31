#include "SceneDocumentEdits.h"
#include "PrefabDocument.h"

#include "Actor.h"
#include "SceneComponent.h"
#include "SceneReflection.h"
#include "SceneSerializer.h"
#include "StaticMeshComponent.h"
#include "TypeRegistry.h"
#include "World.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <set>

namespace Ant::Editor::SceneEdits
{
    namespace
    {
        using Ant::Reflection::PropertyValue;
        using Ant::Reflection::PropertyValueType;
        using Ant::Serialization::PrefabInstance;
        using IdMap = std::map<SceneObjectId, SceneObjectId>;

        SceneObjectId FreshId()
        {
            return SceneObjectId::Create(Ant::Guid::NewGuid()).GetValue();
        }

        SceneObjectId Remap(SceneObjectId id, const IdMap& ids)
        {
            const auto entry = ids.find(id);
            return entry != ids.end() ? entry->second : id;
        }

        void RemapProperties(std::vector<ScenePropertyRecord>& properties, const IdMap& ids)
        {
            for (auto& property : properties)
            {
                if (property.m_DeclaredType == PropertyValueType::SceneObjectReference)
                {
                    property.m_Value = PropertyValue::FromSceneObjectReference(
                        Remap(property.m_Value.AsSceneObjectReference().m_Id, ids));
                }
            }
        }

        void RemapActor(SceneActorRecord& actor, const IdMap& ids)
        {
            actor.m_Id = Remap(actor.m_Id, ids);
            actor.m_RootComponentId = Remap(actor.m_RootComponentId, ids);
            RemapProperties(actor.m_Properties, ids);
            for (auto& component : actor.m_Components)
            {
                component.m_Id = Remap(component.m_Id, ids);
                component.m_OwnerId = actor.m_Id;
                component.m_ParentId = Remap(component.m_ParentId, ids);
                RemapProperties(component.m_Properties, ids);
            }
        }

        void AllocateIds(const SceneActorRecord& actor, IdMap& ids)
        {
            ids.emplace(actor.m_Id, FreshId());
            for (const auto& component : actor.m_Components)
            {
                ids.emplace(component.m_Id, FreshId());
            }
        }

        bool IsSpatial(SceneValidationServices services, std::string_view name)
        {
            auto* type = services.m_TypeRegistry->FindType(name);
            while (type)
            {
                if (type->GetName() == "SceneComponent")
                    return true;
                if (!type->GetBaseType())
                    break;
                type = services.m_TypeRegistry->FindType(*type->GetBaseType());
            }
            return false;
        }

        // Read defaults from the registered factories and serializer, including inherited
        // properties.
        Ant::Result<SceneActorRecord, std::string> MakeDefaultActor(
            SceneValidationServices services, std::string label, std::string_view componentType)
        {
            using Result = Ant::Result<SceneActorRecord, std::string>;
            Ant::Scene::World defaults;
            defaults.SetTypeRegistry(services.m_TypeRegistry);
            if (!defaults.SetActorTypeCatalog(services.m_ActorTypeCatalog))
                return Result::Failure("could not bind scene authoring services");
            auto* actor = defaults.ResolveActor(defaults.SpawnActor(std::move(label)));
            if (!actor)
                return Result::Failure("could not create an Actor");
            auto component = Ant::Scene::CreateDetachedComponentForSceneLoad(
                *services.m_TypeRegistry, componentType);
            if (!component)
                return Result::Failure("unknown or non-constructible component type: " +
                                       std::string(componentType));
            auto* added = actor->AddComponent(std::move(component));
            if (!added)
                return Result::Failure("could not create component");
            if (auto* spatial = Ant::Scene::TryGetSceneComponent(*added))
                actor->SetRootComponent(spatial);
            auto capture =
                Ant::Serialization::CaptureSceneDocument(defaults, Ant::Guid::NewGuid(), services);
            if (!capture)
                return Result::Failure("could not capture reflected factory defaults");
            return Result::Success(capture.GetValue().GetDocument().m_Actors.at(0));
        }

        std::uint64_t ChildCount(const SceneActorRecord& owner, SceneObjectId parent,
                                 SceneObjectId except = {})
        {
            return static_cast<std::uint64_t>(std::count_if(
                owner.m_Components.begin(), owner.m_Components.end(), [&](const auto& item) {
                    return item.m_Id != except && item.m_ParentId == parent;
                }));
        }
    } // namespace

    SceneActorRecord* FindActor(SceneDocument& document, SceneObjectId id)
    {
        for (auto& actor : document.m_Actors)
            if (actor.m_Id == id)
                return &actor;
        return nullptr;
    }

    SceneComponentRecord* FindComponent(SceneDocument& document, SceneObjectId id)
    {
        for (auto& actor : document.m_Actors)
            for (auto& component : actor.m_Components)
                if (component.m_Id == id)
                    return &component;
        return nullptr;
    }

    Ant::Status AddActor(SceneDocument& document, SceneValidationServices services,
                         std::string label, const Ant::Asset::AssetReference* mesh,
                         SceneObjectId& selection)
    {
        if (label.empty())
            return Ant::Status::Failure("Actor label is empty");
        if (mesh && !mesh->IsValid())
            return Ant::Status::Failure("invalid static mesh reference");
        auto result = MakeDefaultActor(services, std::move(label),
                                       mesh ? "StaticMeshComponent" : "SceneComponent");
        if (!result)
            return Ant::Status::Failure(result.GetError());
        auto& actor = result.GetValue();
        selection = actor.m_Id;
        const auto root = actor.m_RootComponentId;
        document.m_ComponentOrder.push_back(root);
        document.m_Actors.push_back(std::move(actor));
        if (mesh)
            return WriteProperty(document, services, root, "StaticMesh",
                                 PropertyValue::FromAssetReference(mesh->ToSerializedString()));
        return Ant::Status::Success();
    }

    Ant::Status AddComponent(SceneDocument& document, SceneValidationServices services,
                             SceneObjectId owner, std::string_view typeName)
    {
        auto* instance = Ant::Serialization::FindPrefabInstance(document, owner);
        auto* actor = FindActor(document, owner);
        if (!actor)
            return Ant::Status::Failure("component owner was not found");
        auto defaults = MakeDefaultActor(services, "Defaults", typeName);
        if (!defaults)
            return Ant::Status::Failure(defaults.GetError());
        auto component = std::move(defaults.GetValue().m_Components.at(0));
        component.m_OwnerId = owner;
        if (IsSpatial(services, typeName))
        {
            if (actor->m_RootComponentId.IsZero() && !instance)
                actor->m_RootComponentId = component.m_Id;
            else if (actor->m_RootComponentId.IsValid())
            {
                component.m_ParentId = actor->m_RootComponentId;
                component.m_SiblingOrder = ChildCount(*actor, component.m_ParentId);
            }
        }
        document.m_ComponentOrder.push_back(component.m_Id);
        if (instance)
            instance->m_LocalComponents.insert(component.m_Id);
        actor->m_Components.push_back(std::move(component));
        return Ant::Status::Success();
    }

    Ant::Status DuplicateActors(SceneDocument& document, std::span<const SceneObjectId> ids,
                                std::vector<SceneObjectId>& copies)
    {
        return AppendActors(document,document,ids,copies,true);
    }

    Ant::Status AppendActors(const SceneDocument& input,SceneDocument& document,std::span<const SceneObjectId> ids,
                             std::vector<SceneObjectId>& copies,bool rename)
    {
        if (ids.empty())
            return Ant::Status::Failure("no actors were provided for duplication");
        std::map<SceneObjectId, const SceneActorRecord*> byId;
        for (const auto& actor : input.m_Actors)
            byId.emplace(actor.m_Id, &actor);
        std::map<SceneObjectId, const PrefabInstance*> instances;
        for (const auto& instance : input.m_PrefabInstances)
            instances.emplace(instance.m_Actor, &instance);

        IdMap mapping;
        std::vector<const SceneActorRecord*> sources;
        sources.reserve(ids.size());
        for (const auto id : ids)
        {
            const auto actor = byId.find(id);
            if (actor == byId.end() || mapping.contains(id))
                return Ant::Status::Failure("each duplicate target must be a distinct authored Actor");
            sources.push_back(actor->second);
            AllocateIds(*actor->second, mapping);
        }

        std::vector<SceneActorRecord> actors;
        std::vector<PrefabInstance> prefabs;
        std::vector<SceneObjectId> components;
        actors.reserve(sources.size());
        copies.reserve(sources.size());
        for (const auto component : input.m_ComponentOrder)
            if (const auto found = mapping.find(component); found != mapping.end())
                components.push_back(found->second);
        for (const auto* source : sources)
        {
            auto copy = *source;
            RemapActor(copy, mapping);
            if (const auto instance = instances.find(source->m_Id); instance != instances.end())
            {
                auto duplicate = *instance->second;
                duplicate.m_Actor = copy.m_Id;
                for (auto& [templateObject, sceneObject] : duplicate.m_Mapping)
                    sceneObject = Remap(sceneObject, mapping);
                duplicate.m_LocalComponents.clear();
                for (const auto local : instance->second->m_LocalComponents)
                    duplicate.m_LocalComponents.insert(Remap(local, mapping));
                prefabs.push_back(std::move(duplicate));
            }
            else if(rename)
            {
                copy.m_Label += " Copy";
                for (auto& property : copy.m_Properties)
                    if (property.m_Name == "DebugLabel")
                        property.m_Value = PropertyValue::FromString(property.m_Value.AsString() + " Copy");
            }
            // Existing destination folders own their color. Only transfer explicit ancestors in use.
            if(&input!=&document)
            {
                auto path=copy.m_EditorFolder;
                while(!path.empty())
                {
                    if(auto folder=input.m_EditorFolders.find(path);folder!=input.m_EditorFolders.end())
                        document.m_EditorFolders.try_emplace(folder->first,folder->second);
                    const auto slash=path.rfind('/');
                    if(slash==std::string::npos) break;
                    path.resize(slash);
                }
            }
            copies.push_back(copy.m_Id);
            actors.push_back(std::move(copy));
        }
        document.m_Actors.insert(document.m_Actors.end(), std::make_move_iterator(actors.begin()),
                                std::make_move_iterator(actors.end()));
        document.m_PrefabInstances.insert(document.m_PrefabInstances.end(), std::make_move_iterator(prefabs.begin()),
                                         std::make_move_iterator(prefabs.end()));
        document.m_ComponentOrder.insert(document.m_ComponentOrder.end(), components.begin(), components.end());
        return Ant::Status::Success();
    }

    Ant::Status Reparent(SceneDocument& document, SceneObjectId id, SceneObjectId parent)
    {
        if (Ant::Serialization::FindPrefabInstance(document, id))
            return Ant::Status::Failure("prefab instance component hierarchy is owned by its template");
        auto* component = FindComponent(document, id);
        if (!component)
            return Ant::Status::Failure("Component to reparent was not found");
        auto* owner = FindActor(document, component->m_OwnerId);
        if (!owner)
            return Ant::Status::Failure("Component has no owner");
        if (component->m_ParentId == parent)
            return Ant::Status::Success();
        if (parent.IsValid())
        {
            const auto* target = FindComponent(document, parent);
            if (!target || target->m_OwnerId != owner->m_Id || id == parent ||
                id == owner->m_RootComponentId)
                return Ant::Status::Failure(
                    "attachment requires a distinct parent on the same Actor and a non-root child");
        }
        if (component->m_ParentId.IsValid())
            for (auto& sibling : owner->m_Components)
                if (sibling.m_ParentId == component->m_ParentId &&
                    sibling.m_SiblingOrder > component->m_SiblingOrder)
                    --sibling.m_SiblingOrder;
        component->m_SiblingOrder = parent.IsValid() ? ChildCount(*owner, parent, id) : 0;
        component->m_ParentId = parent;
        return Ant::Status::Success();
    }

    Ant::Status Remove(SceneDocument& document, SceneValidationServices services, SceneObjectId id,
                       bool removeActor, SceneObjectId& selection)
    {
        IdMap removed;
        if (removeActor)
        {
            auto* actor = FindActor(document, id);
            if (!actor)
                return Ant::Status::Failure("Actor to delete was not found");
            removed.emplace(id, SceneObjectId{});
            for (const auto& component : actor->m_Components)
                removed.emplace(component.m_Id, SceneObjectId{});
            std::erase_if(document.m_Actors, [&](const auto& item) { return item.m_Id == id; });
            std::erase_if(document.m_PrefabInstances, [&](const auto& instance) { return instance.m_Actor == id; });
            if (selection == id)
                selection = {};
        }
        else
        {
            if (Ant::Serialization::FindPrefabInstance(document, id))
                return Ant::Status::Failure("prefab instance component hierarchy is owned by its template");
            const auto* component = FindComponent(document, id);
            if (!component)
                return Ant::Status::Failure("Component to remove was not found");
            auto* owner = FindActor(document, component->m_OwnerId);
            if (auto* instance = Ant::Serialization::FindPrefabInstance(document, owner->m_Id))
                instance->m_LocalComponents.erase(id);
            auto parent = component->m_ParentId;
            const auto previousOrder = component->m_SiblingOrder;
            std::erase_if(owner->m_Components, [&](const auto& item) { return item.m_Id == id; });
            if (owner->m_RootComponentId == id)
            {
                owner->m_RootComponentId = {};
                for (auto& item : owner->m_Components)
                {
                    if ((item.m_ParentId == id || item.m_ParentId.IsZero()) &&
                        IsSpatial(services, item.m_TypeName))
                    {
                        parent = owner->m_RootComponentId = item.m_Id;
                        item.m_ParentId = {};
                        item.m_SiblingOrder = 0;
                        break;
                    }
                }
            }
            else if (parent.IsValid())
                for (auto& sibling : owner->m_Components)
                    if (sibling.m_ParentId == parent && sibling.m_SiblingOrder > previousOrder)
                        --sibling.m_SiblingOrder;
            std::vector<SceneComponentRecord*> children;
            for (auto& item : owner->m_Components)
                if (item.m_ParentId == id)
                    children.push_back(&item);
            std::ranges::sort(children, {}, &SceneComponentRecord::m_SiblingOrder);
            auto order = parent.IsValid() ? ChildCount(*owner, parent) : 0;
            for (auto* child : children)
            {
                child->m_ParentId = parent;
                child->m_SiblingOrder = parent.IsValid() ? order++ : 0;
            }
            removed.emplace(id, SceneObjectId{});
        }
        std::erase_if(document.m_ComponentOrder, [&](auto key) { return removed.contains(key); });
        // Optional inbound references become null. Validation rejects the entire edit
        // if any required reference would be broken.
        for (auto& actor : document.m_Actors)
        {
            RemapProperties(actor.m_Properties, removed);
            for (auto& component : actor.m_Components)
                RemapProperties(component.m_Properties, removed);
        }
        return Ant::Status::Success();
    }

    Ant::Status WriteProperty(SceneDocument& document, SceneValidationServices services,
                              SceneObjectId id, std::string_view name, const PropertyValue& value,
                              bool* changed)
    {
        auto* actor = FindActor(document, id);
        auto* component = actor ? nullptr : FindComponent(document, id);
        if (!actor && !component)
            return Ant::Status::Failure("property target was not found");
        const auto* type =
            services.m_TypeRegistry->FindType(actor ? actor->m_TypeName : component->m_TypeName);
        const auto* info =
            type ? type->FindPropertyRecursive(*services.m_TypeRegistry, std::string(name))
                 : nullptr;
        if (!info || !info->HasFlag(Ant::Reflection::PropertyFlags::Editable) ||
            !info->HasFlag(Ant::Reflection::PropertyFlags::Serializable) ||
            info->GetValueType() != value.GetType())
            return Ant::Status::Failure(
                "property is unknown, read-only, or has a different type: " + std::string(name));
        auto& properties = actor ? actor->m_Properties : component->m_Properties;
        for (auto& record : properties)
        {
            if (record.m_Name == name)
            {
                if (changed)
                    *changed = !record.m_Value.IsSemanticallyEqual(value);
                record.m_Value = value;
                return Ant::Status::Success();
            }
        }
        return Ant::Status::Failure("property is absent from the authored scene: " +
                                    std::string(name));
    }

    void Fork(SceneDocument& document, SceneObjectId& selection, std::span<SceneObjectId> additional)
    {
        document.m_LegacyGameplayBindingDigest.clear();
        IdMap ids;
        for (const auto& actor : document.m_Actors)
            AllocateIds(actor, ids);
        for (auto& actor : document.m_Actors)
            RemapActor(actor, ids);
        for (auto& id : document.m_ComponentOrder)
            id = Remap(id, ids);
        for (auto& instance : document.m_PrefabInstances)
        {
            instance.m_Actor = Remap(instance.m_Actor, ids);
            for (auto& [templateObject, sceneObject] : instance.m_Mapping)
                sceneObject = Remap(sceneObject, ids);
            std::set<SceneObjectId> local;
            for (const auto component : instance.m_LocalComponents)
                local.insert(Remap(component, ids));
            instance.m_LocalComponents.swap(local);
        }
        selection = Remap(selection, ids);
        for (auto& id : additional) id = Remap(id, ids);
        document.m_SceneId = Ant::Guid::NewGuid();
    }
} // namespace Ant::Editor::SceneEdits
