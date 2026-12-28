#include "EditorImGuiPanels.h"

#include "Actor.h"
#include "DebugUIPanel.h"
#include "EditorContext.h"
#include "EditorImGuiTrace.h"
#include "EditorInspectorModel.h"
#include "EditorPropertyFields.h"
#include "EditorSceneDialogs.h"
#include "SceneReflection.h"

#include <algorithm>
#include <optional>
#include <sstream>
#include <string>

namespace Ant::Editor
{
    namespace
    {
#if defined(_WIN32)
        using Value = Ant::Reflection::PropertyValue;
        using Id = Ant::Scene::SceneObjectId;

        std::string DisplayValue(const Value& value)
        {
            using Type = Ant::Reflection::PropertyValueType;
            std::ostringstream out;
            switch (value.GetType())
            {
            case Type::Bool: return value.AsBool() ? "true" : "false";
            case Type::Int64: out << value.AsInt64(); break;
            case Type::UInt64: out << value.AsUInt64(); break;
            case Type::Float: out << value.AsFloat(); break;
            case Type::Double: out << value.AsDouble(); break;
            case Type::Vector2: out << value.AsVector2().X() << ", " << value.AsVector2().Y(); break;
            case Type::Vector3: out << value.AsVector3().X() << ", " << value.AsVector3().Y() << ", " << value.AsVector3().Z(); break;
            case Type::Quaternion:
            {
                const auto& q = value.AsQuaternion();
                out << q.X() << ", " << q.Y() << ", " << q.Z() << ", " << q.W();
                break;
            }
            case Type::LinearColor:
            {
                const auto& c = value.AsLinearColor();
                out << c.R() << ", " << c.G() << ", " << c.B() << ", " << c.A();
                break;
            }
            case Type::Transform:
            {
                const auto& p = value.AsTransform().GetLocation();
                out << "Location (" << p.X() << ", " << p.Y() << ", " << p.Z() << ')';
                break;
            }
            default: return PropertyText(value);
            }
            return out.str();
        }
#endif
        class InspectorPanel final : public Ant::DebugUI::IDebugUIPanel
        {
        public:
            InspectorPanel(EditorContext& context, EditorSceneDialogs& dialogs)
                : m_Context(context), m_Dialogs(dialogs), m_Model(context.GetTypeRegistry()) {}

            std::string_view GetName() const noexcept override { return "Inspector"; }

            void Draw(const Ant::DebugUI::DebugUIFrameContext&) override
            {
#if defined(_WIN32)
                if (ImGui::Begin("Inspector"))
                {
                    const auto snapshot = m_Model.BuildSnapshot(m_Context.GetWorld(), m_Context.GetSelection());
                    const Id actor = m_Context.GetDocument().GetSelectedActorId();
                    if (m_Draft && (m_Draft->m_Actor != actor || m_Draft->m_Scene != m_Context.GetDocument().GetSceneId() ||
                        m_Draft->m_Revision != m_Context.GetWorld().GetMutationRevision() || m_Dialogs.IsBusy()))
                        m_Draft.reset();
                    if (!snapshot.m_bHasActor) ImGui::TextUnformatted("No selection");
                    else
                    {
                        ImGui::BeginDisabled(m_Dialogs.IsBusy() || m_Context.IsPlaying());
                        ImGui::TextWrapped("%s", snapshot.m_DisplayLabel.c_str());
                        if (ImGui::Button("Rename..."))
                            BeginEdit(actor, "DebugLabel", Kind::Label, Value::FromString(snapshot.m_DisplayLabel));
                        ImGuiTrace::TraceLastItem("Inspector", "LabelInput", "Label");
                        if (ImGui::Button("Edit transform..."))
                            BeginEdit(actor, "Transform", Kind::Transform, Value::FromTransform(snapshot.m_WorldTransform));
                        DrawRows(snapshot, actor);
                        const auto prefab = m_Context.GetDocument().GetPrefabInstance(actor);
                        if (prefab)
                            DrawPrefabOverrides(*prefab);
                        if (!prefab && ImGui::BeginCombo("Add component", "Choose type"))
                        {
                            for (const auto* type : m_Context.GetTypeRegistry().GetTypes())
                            {
                                if (type->GetName() == Ant::Script::ManagedComponentTypeName ||
                                    Ant::Script::IsManagedFieldComponentType(type->GetName()))
                                    continue;
                                if (Ant::Scene::FindSceneComponentTypeDescriptor(m_Context.GetTypeRegistry(), type->GetName()) &&
                                    type->IsConstructible() && ImGui::Selectable(type->GetName().c_str()))
                                    m_Dialogs.Report(m_Context.GetDocument().AddComponent(actor, type->GetName()));
                            }
                            ImGui::EndCombo();
                        }
                        DrawManagedTypes(actor);
                        for (const EditorInspectorComponentRow& component : snapshot.m_Components)
                            DrawComponent(snapshot, component, prefab.has_value());
                        ImGui::EndDisabled();
                    }
                    DrawEdit();
                }
                ImGui::End();
#endif
            }

        private:
#if defined(_WIN32)
            enum class Kind { Property, ManagedField, Label, Transform };
            struct Draft
            {
                Id m_Actor;
                Id m_Target;
                Ant::Guid m_Scene;
                std::uint64_t m_Revision;
                std::string m_Name;
                Kind m_Kind;
                Value m_Value;
                std::string m_Text;
                std::string m_Error;
            };

            void DrawRows(const EditorInspectorSnapshot& snapshot, Id target)
            {
                for (const auto& row : snapshot.m_PropertyRows)
                {
                    if (row.m_TargetId != target || row.m_PropertyPath == "Actor.DebugLabel") continue;
                    ImGui::PushID(row.m_PropertyPath.c_str());
                    ImGui::TextWrapped("%s  %s", row.m_DisplayName.c_str(), DisplayValue(row.m_Value).c_str());
                    if (row.m_bEditable)
                    {
                        ImGui::SameLine();
                        if (ImGui::SmallButton("Edit")) BeginEdit(target, row.m_PropertyName, Kind::Property, row.m_Value);
                    }
                    ImGui::PopID();
                }
            }

            void DrawPrefabOverrides(const Ant::Serialization::PrefabInstance& instance)
            {
                if (!ImGui::TreeNode("Prefab overrides"))
                    return;
                ImGui::TextUnformatted(instance.m_Asset.GetPath().c_str());
                ImGui::Text("Revision %llu", static_cast<unsigned long long>(instance.m_Revision));
                for (const auto& key : instance.m_Overrides)
                {
                    const auto id = instance.m_Mapping.at(key.m_TemplateObject);
                    const auto description = key.m_Property + " / " + id.ToString();
                    ImGui::PushID(description.c_str());
                    ImGui::TextWrapped("%s", description.c_str());
                    if (ImGui::SmallButton("Apply to prefab"))
                        m_Dialogs.Report(m_Context.GetDocument().ApplyPrefabOverride(id, key.m_Property));
                    ImGui::SameLine();
                    if (ImGui::SmallButton("Revert override"))
                        m_Dialogs.Report(m_Context.GetDocument().RevertPrefabOverride(id, key.m_Property));
                    ImGui::PopID();
                }
                ImGui::TreePop();
            }

            void DrawComponent(const EditorInspectorSnapshot& snapshot,
                               const EditorInspectorComponentRow& component, bool fromPrefab)
            {
                if (Ant::Script::IsManagedFieldComponentType(component.m_TypeName))
                    return;
                if (component.m_TypeName == Ant::Script::ManagedComponentTypeName)
                {
                    DrawManagedComponent(component.m_Id);
                    return;
                }
                ImGui::PushID(component.m_Id.ToString().c_str());
                if (ImGui::TreeNodeEx("component", ImGuiTreeNodeFlags_DefaultOpen, "%s%s",
                    component.m_DisplayName.c_str(), component.m_bRoot ? " (root)" : ""))
                {
                    if (!component.m_Diagnostics.empty()) ImGui::TextWrapped("%s", component.m_Diagnostics.c_str());
                    DrawRows(snapshot, component.m_Id);
                    if (!fromPrefab && component.m_bSpatial && !component.m_bRoot &&
                        ImGui::BeginCombo("Parent", component.m_ParentId.IsValid() ? component.m_ParentId.ToString().c_str() : "None"))
                    {
                        if (ImGui::Selectable("None", !component.m_ParentId.IsValid()))
                            m_Dialogs.Report(m_Context.GetDocument().ReparentComponent(component.m_Id, {}));
                        for (const auto& other : snapshot.m_Components)
                        {
                            if (!other.m_bSpatial || other.m_Id == component.m_Id) continue;
                            const std::string label = other.m_TypeName + " / " + other.m_Id.ToString();
                            if (ImGui::Selectable(label.c_str(), component.m_ParentId == other.m_Id))
                                m_Dialogs.Report(m_Context.GetDocument().ReparentComponent(component.m_Id, other.m_Id));
                        }
                        ImGui::EndCombo();
                    }
                    if (!fromPrefab && ImGui::SmallButton("Remove component"))
                        m_Dialogs.Report(m_Context.GetDocument().RemoveComponent(component.m_Id));
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }

            void DrawManagedTypes(Id actor)
            {
                if (!ImGui::BeginCombo("Add C# component", "Choose type"))
                    return;
                m_Context.EnsureManagedComponentSchema();
                if (ImGui::Selectable("Refresh C# types"))
                    (void)m_Context.RefreshManagedComponentSchema();
                const auto& diagnostic = m_Context.GetManagedComponentSchemaDiagnostic();
                if (!diagnostic.empty())
                    ImGui::TextWrapped("%s", diagnostic.c_str());
                for (const auto& type : m_Context.GetManagedComponentSchema().m_Types)
                {
                    ImGui::PushID(type.m_Id.c_str());
                    if (ImGui::Selectable(type.m_DisplayName.c_str()))
                    {
                        const auto added = m_Context.GetDocument().AddManagedComponent(actor, type.m_Id);
                        if (!added)
                            m_Dialogs.Report(Ant::Status::Failure(added.GetError()));
                    }
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }

            void DrawManagedComponent(Id id)
            {
                using namespace Ant::Script;
                m_Context.EnsureManagedComponentSchema();
                const auto component = m_Context.InspectManagedComponent(id);
                if (!component)
                    return;
                const auto& schema = m_Context.GetManagedComponentSchema();
                const auto* type = schema.FindType(component->m_Type);
                if (!type)
                    type = schema.FindClrType(component->m_Type);
                ImGui::PushID(id.ToString().c_str());
                if (ImGui::TreeNodeEx("managed", ImGuiTreeNodeFlags_DefaultOpen, "%s",
                    type ? type->m_DisplayName.c_str() : component->m_Type.c_str()))
                {
                    const auto& diagnostic = m_Context.GetManagedComponentSchemaDiagnostic();
                    if (!diagnostic.empty())
                        ImGui::TextWrapped("%s", diagnostic.c_str());
                    if (!type)
                        ImGui::TextWrapped("The C# type is missing. Restore its declaration and refresh C# types.");
                    if (type)
                    {
                        for (const auto& field : type->m_Fields)
                        {
                            ImGui::PushID(field.m_Id.c_str());
                            try
                            {
                                const auto value = component->GetFieldValue(field);
                                ValidateManagedFieldValue(field.m_Kind, value);
                                ImGui::TextWrapped("%s  %s", field.m_DisplayName.c_str(), DisplayValue(value).c_str());
                                ImGui::SameLine();
                                if (ImGui::SmallButton("Edit"))
                                    BeginEdit(id, field.m_Id, Kind::ManagedField, value);
                            }
                            catch (const std::exception& error)
                            {
                                ImGui::TextWrapped("%s  %s", field.m_DisplayName.c_str(), error.what());
                            }
                            ImGui::PopID();
                        }
                    }
                    for (const auto& field : component->m_Fields)
                        if (!type || !type->FindField(field.m_Field))
                            ImGui::TextWrapped("%s  %s (stored)", field.m_Field.c_str(), DisplayValue(field.m_Value).c_str());
                    const auto prefab = m_Context.GetDocument().GetPrefabInstance(id);
                    if ((!prefab || prefab->m_LocalComponents.contains(id)) && ImGui::SmallButton("Remove component"))
                        m_Dialogs.Report(m_Context.GetDocument().RemoveComponent(id));
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }

            void DrawManagedReferencePicker(Draft& draft)
            {
                using Type = Ant::Reflection::PropertyValueType;
                if (draft.m_Value.GetType() == Type::SceneObjectReference && ImGui::BeginCombo("Choose actor", "Scene actors"))
                {
                    if (ImGui::Selectable("None"))
                        draft.m_Text.clear();
                    m_Context.GetWorld().ForEachActor([&](const Ant::Scene::Actor& actor) {
                        const auto id = actor.GetSceneObjectId().ToString();
                        ImGui::PushID(id.c_str());
                        if (ImGui::Selectable(actor.GetDebugLabel().c_str(), draft.m_Text == id))
                            draft.m_Text = id;
                        ImGui::PopID();
                    });
                    ImGui::EndCombo();
                }
                if (draft.m_Value.GetType() == Type::AssetReference && ImGui::BeginCombo("Choose asset", "Project assets"))
                {
                    if (ImGui::Selectable("None"))
                        draft.m_Text.clear();
                    for (const auto& entry : m_Context.GetAssetBrowserModel().GetEntries())
                    {
                        if (ImGui::Selectable(entry.m_AssetPathText.c_str()))
                            draft.m_Text = entry.m_AssetPathText;
                    }
                    ImGui::EndCombo();
                }
            }

            void BeginEdit(Id target, const std::string& name, Kind kind, const Value& value)
            {
                m_Draft.emplace(Draft{m_Context.GetDocument().GetSelectedActorId(), target, m_Context.GetDocument().GetSceneId(),
                    m_Context.GetWorld().GetMutationRevision(), name, kind, value, PropertyText(value), {}});
            }

            void DrawEdit()
            {
                constexpr const char* title = "Edit value";
                if (m_Draft && !ImGui::IsPopupOpen(title)) ImGui::OpenPopup(title);
                if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
                if (m_Draft)
                {
                    Draft& draft = *m_Draft;
                    ImGui::TextUnformatted(draft.m_Name.c_str());
                    if (draft.m_Kind == Kind::ManagedField)
                        DrawManagedReferencePicker(draft);
                    const bool valid = DrawPropertyFields(draft.m_Value, draft.m_Text);
                    if (!draft.m_Error.empty()) ImGui::TextWrapped("%s", draft.m_Error.c_str());
                    ImGui::BeginDisabled(!valid);
                    if (ImGui::Button("Apply") || (valid && ImGui::IsKeyPressed(ImGuiKey_Enter)))
                    {
                        auto& doc = m_Context.GetDocument();
                        Ant::Status result = Ant::Status::Success();
                        switch (draft.m_Kind)
                        {
                        case Kind::Label: result = doc.RenameActor(draft.m_Target, draft.m_Value.AsString()); break;
                        case Kind::Transform: result = doc.SetTransform(draft.m_Target, draft.m_Value.AsTransform()); break;
                        case Kind::Property: result = doc.SetProperty(draft.m_Target, draft.m_Name, draft.m_Value); break;
                        case Kind::ManagedField: result = doc.SetManagedField(draft.m_Target, draft.m_Name, draft.m_Value); break;
                        }
                        if (result) m_Draft.reset();
                        else draft.m_Error = result.GetError();
                    }
                    ImGui::EndDisabled();
                    ImGui::SameLine();
                    if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) m_Draft.reset();
                }
                if (!m_Draft) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            std::optional<Draft> m_Draft;
#endif
            EditorContext& m_Context;
            EditorSceneDialogs& m_Dialogs;
            EditorInspectorModel m_Model;
        };
    }

    Ant::UniquePtr<Ant::DebugUI::IDebugUIPanel> CreateInspectorPanel(EditorContext& context, EditorSceneDialogs& dialogs)
    {
        return Ant::MakeUnique<InspectorPanel>(context, dialogs);
    }
}
