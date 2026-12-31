#include "EditorInspectorModel.h"

#include "Actor.h"
#include "ActorComponent.h"
#include "EditorSelection.h"
#include "PropertyFlags.h"
#include "PropertyInfo.h"
#include "SceneReflection.h"
#include "SceneComponent.h"
#include "TypeInfo.h"
#include "TypeRegistry.h"
#include "World.h"

#include <algorithm>
#include <charconv>
#include <optional>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace Ant::Editor
{
    namespace
    {
        void GatherProperties(
            const Ant::Reflection::TypeInfo& type,
            const Ant::Reflection::TypeRegistry& registry,
            std::vector<const Ant::Reflection::PropertyInfo*>& properties)
        {
            if (type.GetBaseType().has_value())
            {
                if (const Ant::Reflection::TypeInfo* baseType = registry.FindType(*type.GetBaseType()))
                {
                    GatherProperties(*baseType, registry, properties);
                }
            }

            for (const Ant::Reflection::PropertyInfo& property : type.GetProperties())
            {
                properties.push_back(&property);
            }
        }

        std::string_view PropertyValueTypeName(Ant::Reflection::PropertyValueType type) noexcept
        {
            switch (type)
            {
            case Ant::Reflection::PropertyValueType::None:
                return "None";
            case Ant::Reflection::PropertyValueType::Unsupported:
                return "Unsupported";
            case Ant::Reflection::PropertyValueType::Bool:
                return "Bool";
            case Ant::Reflection::PropertyValueType::Int64:
                return "Int64";
            case Ant::Reflection::PropertyValueType::UInt64:
                return "UInt64";
            case Ant::Reflection::PropertyValueType::Float:
                return "Float";
            case Ant::Reflection::PropertyValueType::Double:
                return "Double";
            case Ant::Reflection::PropertyValueType::String:
                return "String";
            case Ant::Reflection::PropertyValueType::Vector2:
                return "Vector2";
            case Ant::Reflection::PropertyValueType::Vector3:
                return "Vector3";
            case Ant::Reflection::PropertyValueType::Quaternion:
                return "Quaternion";
            case Ant::Reflection::PropertyValueType::Transform:
                return "Transform";
            case Ant::Reflection::PropertyValueType::LinearColor:
                return "LinearColor";
            case Ant::Reflection::PropertyValueType::AssetReference:
                return "AssetReference";
            case Ant::Reflection::PropertyValueType::SceneObjectReference:
                return "SceneObjectReference";
            }

            return "Unsupported";
        }

        void AddPropertyRows(
            EditorInspectorSnapshot& snapshot,
            const Ant::Reflection::TypeRegistry& registry,
            const Ant::Reflection::TypeInfo& type,
            const void* object,
            Ant::Scene::SceneObjectId targetId,
            const std::string& pathPrefix)
        {
            std::vector<const Ant::Reflection::PropertyInfo*> properties;
            GatherProperties(type, registry, properties);

            for (const Ant::Reflection::PropertyInfo* property : properties)
            {
                Ant::Reflection::PropertyAccessResult value = property->GetValue(object);
                EditorInspectorPropertyRow row;
                row.m_TargetId = targetId;
                row.m_PropertyName = property->GetName();
                row.m_DisplayName = property->GetMetadata().m_DisplayName.empty()
                    ? property->GetName()
                    : property->GetMetadata().m_DisplayName;
                row.m_PropertyPath = pathPrefix + "." + property->GetName();
                row.m_ValueType = property->GetValueType();
                row.m_ValueTypeName = std::string(PropertyValueTypeName(property->GetValueType()));
                row.m_bReadOnly = property->HasFlag(Ant::Reflection::PropertyFlags::ReadOnly);
                row.m_bAdvanced = property->HasFlag(Ant::Reflection::PropertyFlags::Advanced);
                row.m_bEditable = property->HasFlag(Ant::Reflection::PropertyFlags::Editable)
                    && !row.m_bReadOnly
                    && property->GetValueType() != Ant::Reflection::PropertyValueType::Unsupported;
                row.m_Category = property->GetMetadata().m_Category;
                row.m_MinValue = property->GetMetadata().m_MinValue;
                row.m_MaxValue = property->GetMetadata().m_MaxValue;
                if (value.m_bSuccess)
                {
                    row.m_Value = value.m_Value;
                }
                else
                {
                    row.m_bEditable = false;
                    row.m_Diagnostics = value.m_Message;
                }
                snapshot.m_PropertyRows.push_back(std::move(row));
            }
        }

        struct ResolvedPropertyTarget
        {
            void* m_Object = nullptr;
            const Ant::Reflection::PropertyInfo* m_Property = nullptr;
            Ant::Scene::ComponentHandle m_ComponentHandle;
        };

        struct ComponentSelector
        {
            std::string m_TypeName;
            std::optional<std::uint32_t> m_HandleIndex;
        };

        std::optional<std::uint32_t> ParseComponentHandleIndex(std::string_view text)
        {
            std::uint32_t index = 0;
            const char* const begin = text.data();
            const char* const end = text.data() + text.size();
            const std::from_chars_result result = std::from_chars(begin, end, index);
            if (result.ec != std::errc{} || result.ptr != end)
            {
                return std::nullopt;
            }
            return index;
        }

        ComponentSelector ParseComponentSelector(std::string selector)
        {
            const std::size_t disambiguator = selector.find('#');
            if (disambiguator == std::string::npos)
            {
                return ComponentSelector{ .m_TypeName = std::move(selector) };
            }

            ComponentSelector parsed;
            parsed.m_TypeName = selector.substr(0, disambiguator);
            parsed.m_HandleIndex = ParseComponentHandleIndex(
                std::string_view(selector).substr(disambiguator + 1));
            return parsed;
        }

        std::string BuildComponentPathPrefix(
            const Ant::Scene::ActorComponent& component,
            const std::string& typeName,
            bool bDisambiguate)
        {
            if (!bDisambiguate)
            {
                return "Components[" + typeName + "]";
            }

            return "Components[" + typeName + "#" + std::to_string(component.GetHandle().m_Index) + "]";
        }

        ResolvedPropertyTarget ResolvePropertyTarget(
            Ant::Scene::Actor& actor,
            const Ant::Reflection::TypeRegistry& registry,
            const std::string& propertyPath)
        {
            if (propertyPath.rfind("Actor.", 0) == 0)
            {
                const std::string propertyName = propertyPath.substr(6);
                const Ant::Reflection::TypeInfo* actorType = registry.FindType("Actor");
                return ResolvedPropertyTarget{
                    .m_Object = &actor,
                    .m_Property = actorType != nullptr ? actorType->FindPropertyRecursive(registry, propertyName) : nullptr,
                };
            }

            constexpr std::string_view ComponentPrefix = "Components[";
            if (propertyPath.rfind(ComponentPrefix, 0) != 0)
            {
                return {};
            }

            const std::size_t selectorEnd = propertyPath.find(']', ComponentPrefix.size());
            if (selectorEnd == std::string::npos || selectorEnd + 2 >= propertyPath.size())
            {
                return {};
            }

            ComponentSelector selector = ParseComponentSelector(
                propertyPath.substr(ComponentPrefix.size(), selectorEnd - ComponentPrefix.size()));
            const std::string propertyName = propertyPath.substr(selectorEnd + 2);

            Ant::Scene::ActorComponent* componentTarget = nullptr;
            actor.ForEachComponent(
                [&](Ant::Scene::ActorComponent& component)
                {
                    if (componentTarget != nullptr)
                    {
                        return;
                    }

                    if (Ant::Scene::GetComponentReflectionTypeName(component) == selector.m_TypeName
                        && (!selector.m_HandleIndex.has_value()
                            || component.GetHandle().m_Index == *selector.m_HandleIndex))
                    {
                        componentTarget = &component;
                    }
                });

            const Ant::Reflection::TypeInfo* componentType = registry.FindType(selector.m_TypeName);
            return ResolvedPropertyTarget{
                .m_Object = componentTarget,
                .m_Property = componentType != nullptr ? componentType->FindPropertyRecursive(registry, propertyName) : nullptr,
                .m_ComponentHandle = componentTarget != nullptr
                    ? componentTarget->GetHandle()
                    : Ant::Scene::ComponentHandle{},
            };
        }

        ResolvedPropertyTarget ResolvePropertyTargetByIdentity(
            Ant::Scene::Actor& actor,
            const Ant::Reflection::TypeRegistry& registry,
            Ant::Scene::ComponentHandle componentHandle,
            const std::string& propertyPath)
        {
            if (!componentHandle.IsValid())
            {
                if (propertyPath.rfind("Actor.", 0) != 0)
                {
                    return {};
                }

                const Ant::Reflection::TypeInfo* actorType = registry.FindType("Actor");
                return ResolvedPropertyTarget{
                    .m_Object = &actor,
                    .m_Property = actorType != nullptr
                        ? actorType->FindPropertyRecursive(registry, propertyPath.substr(6))
                        : nullptr,
                };
            }

            constexpr std::string_view ComponentPrefix = "Components[";
            if (propertyPath.rfind(ComponentPrefix, 0) != 0)
            {
                return {};
            }

            const std::size_t selectorEnd = propertyPath.find(']', ComponentPrefix.size());
            if (selectorEnd == std::string::npos || selectorEnd + 2 >= propertyPath.size())
            {
                return {};
            }

            const ComponentSelector selector = ParseComponentSelector(
                propertyPath.substr(ComponentPrefix.size(), selectorEnd - ComponentPrefix.size()));
            Ant::Scene::ActorComponent* componentTarget = nullptr;
            actor.ForEachComponent(
                [&](Ant::Scene::ActorComponent& component)
                {
                    if (component.GetHandle() == componentHandle)
                    {
                        componentTarget = &component;
                    }
                });
            if (componentTarget == nullptr
                || Ant::Scene::GetComponentReflectionTypeName(*componentTarget) != selector.m_TypeName)
            {
                return {};
            }

            const Ant::Reflection::TypeInfo* componentType = registry.FindType(selector.m_TypeName);
            return ResolvedPropertyTarget{
                .m_Object = componentTarget,
                .m_Property = componentType != nullptr
                    ? componentType->FindPropertyRecursive(registry, propertyPath.substr(selectorEnd + 2))
                    : nullptr,
                .m_ComponentHandle = componentHandle,
            };
        }

        bool ApplyPropertyValue(
            Ant::Scene::World& world,
            const Ant::Reflection::TypeRegistry& registry,
            Ant::Scene::ActorHandle actorHandle,
            Ant::Scene::ComponentHandle componentHandle,
            const std::string& propertyPath,
            const Ant::Reflection::PropertyValue& value)
        {
            Ant::Scene::Actor* actor = world.ResolveActor(actorHandle);
            if (actor == nullptr || actor->IsPendingKill())
            {
                return false;
            }

            ResolvedPropertyTarget target = ResolvePropertyTargetByIdentity(
                *actor,
                registry,
                componentHandle,
                propertyPath);
            if (target.m_Object == nullptr || target.m_Property == nullptr)
            {
                return false;
            }

            if (!target.m_Property->HasFlag(Ant::Reflection::PropertyFlags::Editable)
                || target.m_Property->HasFlag(Ant::Reflection::PropertyFlags::ReadOnly)
                || target.m_Property->GetValueType() == Ant::Reflection::PropertyValueType::Unsupported)
            {
                return false;
            }

            return target.m_Property->SetValue(target.m_Object, value).m_bSuccess;
        }
    }

    const EditorInspectorPropertyRow* EditorInspectorSnapshot::FindPropertyRow(
        const std::string& propertyPath) const noexcept
    {
        for (const EditorInspectorPropertyRow& row : m_PropertyRows)
        {
            if (row.m_PropertyPath == propertyPath)
            {
                return &row;
            }
        }

        return nullptr;
    }

    EditorInspectorModel::EditorInspectorModel(
        const Ant::Reflection::TypeRegistry& registry) noexcept
        : m_Registry(registry)
    {
    }

    const Ant::Reflection::TypeRegistry& EditorInspectorModel::GetTypeRegistry() const noexcept
    {
        return m_Registry;
    }

    EditorInspectorSnapshot EditorInspectorModel::BuildSnapshot(
        const Ant::Scene::World& world,
        const EditorSelection& selection) const
    {
        EditorInspectorSnapshot snapshot;
        const Ant::Scene::Actor* actor = world.ResolveActor(selection.GetSelectedActor());
        if (actor == nullptr || actor->IsPendingKill())
        {
            return snapshot;
        }

        const Ant::Reflection::TypeRegistry& registry = m_Registry;

        snapshot.m_bHasActor = true;
        snapshot.m_ActorHandle = actor->GetHandle();
        snapshot.m_DisplayLabel = actor->GetDebugLabel();
        snapshot.m_WorldTransform = actor->GetActorTransform();
        if (const Ant::Scene::SceneComponent* rootComponent = actor->GetRootComponent())
        {
            snapshot.m_LocalTransform = rootComponent->GetRelativeTransform();
        }

        if (const Ant::Reflection::TypeInfo* actorType = registry.FindType("Actor"))
        {
            AddPropertyRows(snapshot, registry, *actorType, actor, actor->GetSceneObjectId(), "Actor");
        }

        std::unordered_map<std::string, std::size_t> componentTypeCounts;
        actor->ForEachComponent(
            [&componentTypeCounts](const Ant::Scene::ActorComponent& component)
            {
                ++componentTypeCounts[Ant::Scene::GetComponentReflectionTypeName(component)];
            });

        actor->ForEachComponent(
            [&snapshot, &registry, &componentTypeCounts, actor](const Ant::Scene::ActorComponent& component)
            {
                const std::string typeName = Ant::Scene::GetComponentReflectionTypeName(component);
                const Ant::Reflection::TypeInfo* componentType =
                    typeName.empty() ? nullptr : registry.FindType(typeName);
                const auto* spatial = Ant::Scene::TryGetSceneComponent(component);
                const auto* parent = spatial != nullptr ? spatial->GetAttachParent() : nullptr;
                snapshot.m_Components.push_back(EditorInspectorComponentRow{
                    .m_Handle = component.GetHandle(),
                    .m_Id = component.GetSceneObjectId(),
                    .m_ParentId = parent != nullptr ? parent->GetSceneObjectId() : Ant::Scene::SceneObjectId{},
                    .m_bSpatial = spatial != nullptr,
                    .m_bRoot = spatial != nullptr && spatial == actor->GetRootComponent(),
                    .m_DisplayName = componentType != nullptr
                        ? typeName
                        : "<Unregistered Component>",
                    .m_TypeName = typeName,
                    .m_Diagnostics = componentType != nullptr
                        ? component.GetAuthoringDiagnostic()
                        : "unregistered dynamic component type",
                    .m_bActive = component.IsActive(),
                });

                if (componentType != nullptr)
                {
                    AddPropertyRows(
                        snapshot,
                        registry,
                        *componentType,
                        &component,
                        component.GetSceneObjectId(),
                        BuildComponentPathPrefix(component, typeName, componentTypeCounts[typeName] > 1));
                }
            });

        return snapshot;
    }

    EditorInspectorSnapshot EditorInspectorModel::BuildSharedSnapshot(
        const Ant::Scene::World& world, const EditorSelection& selection) const
    {
        auto result=BuildSnapshot(world,selection);
        const auto others=selection.GetAdditionalActors();
        if (!result.m_bHasActor || others.empty()) return result;

        // A property path containing a component handle is only local to
        // one actor. Never match those by guessed component order.
        std::erase_if(result.m_PropertyRows,[](const auto& row){
            return !row.m_bEditable || !row.m_Diagnostics.empty() ||
                   !row.m_PropertyPath.starts_with("Components[") ||
                   row.m_PropertyPath.find('#')!=std::string::npos ||
                   row.m_PropertyName=="RelativeTransform";
        });
        // Resolve the reflection plan once. Reading a second full inspector
        // snapshot for each selected actor would allocate labels, detailed
        // diagnostics and paths that can never be displayed in this view.
        struct UniqueComponent
        {
            const Ant::Scene::ActorComponent* match=nullptr;
            bool ambiguous=false;
        };
        struct Field
        {
            EditorInspectorPropertyRow* row;
            const Ant::Reflection::PropertyInfo* access;
            UniqueComponent* owner;
        };
        std::unordered_map<std::string,UniqueComponent> required;
        std::vector<Field> fields;
        for(auto& row:result.m_PropertyRows)
        {
            const auto owner=std::ranges::find(result.m_Components,row.m_TargetId,&EditorInspectorComponentRow::m_Id);
            if(owner==result.m_Components.end()) continue;
            const auto* type=m_Registry.FindType(owner->m_TypeName);
            const auto* property=type?type->FindPropertyRecursive(m_Registry,row.m_PropertyName):nullptr;
            if(!property || property->GetValueType()!=row.m_ValueType) continue;
            row.m_SelectionTargets.reserve(others.size()+1);
            row.m_SelectionTargets.push_back(row.m_TargetId);
            fields.push_back({&row,property,&required[owner->m_TypeName]});
        }
        for(const auto handle:others)
        {
            if(fields.empty()) break;
            const auto* actor=world.ResolveActor(handle);
            if(!actor || actor->IsPendingKill()) return {};
            for(auto& [type,candidate]:required) candidate={};
            actor->ForEachComponent([&](const auto& component) {
                const auto it=required.find(Ant::Scene::GetComponentReflectionTypeName(component));
                if(it==required.end()) return;
                if(it->second.match) it->second.ambiguous=true;
                it->second.match=&component;
            });
            std::erase_if(fields,[](const Field& field) {
                const auto* target=field.owner->match;
                if(!target || field.owner->ambiguous) return true;
                const auto value=field.access->GetValue(target);
                if(!value.m_bSuccess) return true;
                field.row->m_bMixed |= !field.row->m_Value.IsSemanticallyEqual(value.m_Value);
                field.row->m_SelectionTargets.push_back(target->GetSceneObjectId());
                return false;
            });
        }
        std::erase_if(result.m_PropertyRows,[&](const auto& row){
            return row.m_SelectionTargets.size()!=others.size()+1;
        });
        std::erase_if(result.m_Components,[&](const auto& component){
            return std::ranges::none_of(result.m_PropertyRows,[&](const auto& row){
                    return row.m_TargetId==component.m_Id;
                });
        });
        std::erase_if(result.m_PropertyRows,[&](const auto& row){
            return std::ranges::none_of(result.m_Components,[&](const auto& component){
                return row.m_TargetId==component.m_Id;
            });
        });
        return result;
    }

    bool EditorInspectorModel::SetSelectedActorLabel(
        Ant::Scene::World& world,
        const EditorSelection& selection,
        std::string label) const
    {
        Ant::Scene::Actor* actor = world.ResolveActor(selection.GetSelectedActor());
        if (actor == nullptr || actor->IsPendingKill())
        {
            return false;
        }

        actor->SetDebugLabel(std::move(label));
        return true;
    }

    bool EditorInspectorModel::SetSelectedActorTransform(
        Ant::Scene::World& world,
        const EditorSelection& selection,
        const Ant::Math::Transform& transform) const
    {
        Ant::Scene::Actor* actor = world.ResolveActor(selection.GetSelectedActor());
        if (actor == nullptr || actor->IsPendingKill() || actor->GetRootComponent() == nullptr)
        {
            return false;
        }

        actor->SetActorTransform(transform);
        return true;
    }

    bool EditorInspectorModel::SetSelectedProperty(
        Ant::Scene::World& world,
        const EditorSelection& selection,
        const std::string& propertyPath,
        const Ant::Reflection::PropertyValue& value) const
    {
        Ant::Scene::Actor* actor = world.ResolveActor(selection.GetSelectedActor());
        if (actor == nullptr || actor->IsPendingKill())
        {
            return false;
        }

        ResolvedPropertyTarget target = ResolvePropertyTarget(*actor, m_Registry, propertyPath);
        if (target.m_Object == nullptr || target.m_Property == nullptr)
        {
            return false;
        }

        if (!target.m_Property->HasFlag(Ant::Reflection::PropertyFlags::Editable)
            || target.m_Property->HasFlag(Ant::Reflection::PropertyFlags::ReadOnly)
            || target.m_Property->GetValueType() == Ant::Reflection::PropertyValueType::Unsupported)
        {
            return false;
        }

        Ant::Reflection::PropertyAccessResult oldValue = target.m_Property->GetValue(target.m_Object);
        if (!oldValue.m_bSuccess)
        {
            return false;
        }

        Ant::Reflection::PropertyAccessResult setResult = target.m_Property->SetValue(target.m_Object, value);
        if (!setResult.m_bSuccess)
        {
            return false;
        }

        m_UndoStack.push_back(PropertyEditCommand{
            .m_ActorHandle = actor->GetHandle(),
            .m_ComponentHandle = target.m_ComponentHandle,
            .m_PropertyPath = propertyPath,
            .m_OldValue = oldValue.m_Value,
            .m_NewValue = value,
        });
        m_RedoStack.clear();
        return true;
    }

    bool EditorInspectorModel::CanUndoLastPropertyEdit() const noexcept
    {
        return !m_UndoStack.empty();
    }

    bool EditorInspectorModel::CanRedoLastPropertyEdit() const noexcept
    {
        return !m_RedoStack.empty();
    }

    bool EditorInspectorModel::UndoLastPropertyEdit(
        Ant::Scene::World& world,
        const EditorSelection&) const
    {
        if (m_UndoStack.empty())
        {
            return false;
        }

        const PropertyEditCommand& command = m_UndoStack.back();
        if (!ApplyPropertyValue(
                world,
                m_Registry,
                command.m_ActorHandle,
                command.m_ComponentHandle,
                command.m_PropertyPath,
                command.m_OldValue))
        {
            return false;
        }

        m_RedoStack.push_back(command);
        m_UndoStack.pop_back();
        return true;
    }

    bool EditorInspectorModel::RedoLastPropertyEdit(
        Ant::Scene::World& world,
        const EditorSelection&) const
    {
        if (m_RedoStack.empty())
        {
            return false;
        }

        const PropertyEditCommand& command = m_RedoStack.back();
        if (!ApplyPropertyValue(
                world,
                m_Registry,
                command.m_ActorHandle,
                command.m_ComponentHandle,
                command.m_PropertyPath,
                command.m_NewValue))
        {
            return false;
        }

        m_UndoStack.push_back(command);
        m_RedoStack.pop_back();
        return true;
    }
}
