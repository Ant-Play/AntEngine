#pragma once

#include "ActorHandle.h"
#include "Math/Transform.h"
#include "PropertyValue.h"

#include <optional>
#include <string>
#include <vector>

namespace Ant::Scene
{
    class World;
}

namespace Ant::Reflection
{
    class TypeRegistry;
}

namespace Ant::Editor
{
    class EditorSelection;

    struct EditorInspectorComponentRow
    {
        Ant::Scene::ComponentHandle m_Handle;
        Ant::Scene::SceneObjectId m_Id;
        Ant::Scene::SceneObjectId m_ParentId;
        bool m_bSpatial = false;
        bool m_bRoot = false;
        std::string m_DisplayName;
        std::string m_TypeName;
        std::string m_Diagnostics;
        bool m_bActive = false;
    };

    struct EditorInspectorPropertyRow
    {
        Ant::Scene::SceneObjectId m_TargetId;
        std::string m_PropertyName;
        std::string m_DisplayName;
        std::string m_PropertyPath;
        Ant::Reflection::PropertyValueType m_ValueType = Ant::Reflection::PropertyValueType::Unsupported;
        std::string m_ValueTypeName;
        Ant::Reflection::PropertyValue m_Value;
        bool m_bEditable = false;
        bool m_bReadOnly = false;
        bool m_bAdvanced = false;
        std::string m_Category;
        std::optional<double> m_MinValue;
        std::optional<double> m_MaxValue;
        std::string m_Diagnostics;
        // Populated by BuildSharedSnapshot. Entries correspond to unique
        // components on the selected actors, including the primary actor.
        std::vector<Ant::Scene::SceneObjectId> m_SelectionTargets;
        bool m_bMixed=false;
    };

    struct EditorInspectorSnapshot
    {
        bool m_bHasActor = false;
        Ant::Scene::ActorHandle m_ActorHandle;
        std::string m_DisplayLabel;
        Ant::Math::Transform m_LocalTransform = Ant::Math::Transform::Identity();
        Ant::Math::Transform m_WorldTransform = Ant::Math::Transform::Identity();
        std::vector<EditorInspectorComponentRow> m_Components;
        std::vector<EditorInspectorPropertyRow> m_PropertyRows;

        [[nodiscard]] const EditorInspectorPropertyRow* FindPropertyRow(const std::string& propertyPath) const noexcept;
    };

    class EditorInspectorModel final
    {
    public:
        explicit EditorInspectorModel(const Ant::Reflection::TypeRegistry& registry) noexcept;

        [[nodiscard]] const Ant::Reflection::TypeRegistry& GetTypeRegistry() const noexcept;
        [[nodiscard]] EditorInspectorSnapshot BuildSnapshot(
            const Ant::Scene::World& world,
            const EditorSelection& selection) const;
        [[nodiscard]] EditorInspectorSnapshot BuildSharedSnapshot(
            const Ant::Scene::World& world,
            const EditorSelection& selection) const;
        [[nodiscard]] bool SetSelectedActorLabel(
            Ant::Scene::World& world,
            const EditorSelection& selection,
            std::string label) const;
        [[nodiscard]] bool SetSelectedActorTransform(
            Ant::Scene::World& world,
            const EditorSelection& selection,
            const Ant::Math::Transform& transform) const;
        [[nodiscard]] bool SetSelectedProperty(
            Ant::Scene::World& world,
            const EditorSelection& selection,
            const std::string& propertyPath,
            const Ant::Reflection::PropertyValue& value) const;
        [[nodiscard]] bool CanUndoLastPropertyEdit() const noexcept;
        [[nodiscard]] bool CanRedoLastPropertyEdit() const noexcept;
        [[nodiscard]] bool UndoLastPropertyEdit(
            Ant::Scene::World& world,
            const EditorSelection& selection) const;
        [[nodiscard]] bool RedoLastPropertyEdit(
            Ant::Scene::World& world,
            const EditorSelection& selection) const;

    private:
        struct PropertyEditCommand
        {
            Ant::Scene::ActorHandle m_ActorHandle;
            Ant::Scene::ComponentHandle m_ComponentHandle;
            std::string m_PropertyPath;
            Ant::Reflection::PropertyValue m_OldValue;
            Ant::Reflection::PropertyValue m_NewValue;
        };

        const Ant::Reflection::TypeRegistry& m_Registry;
        mutable std::vector<PropertyEditCommand> m_UndoStack;
        mutable std::vector<PropertyEditCommand> m_RedoStack;
    };
}
