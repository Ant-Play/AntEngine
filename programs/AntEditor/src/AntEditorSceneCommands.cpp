#include "AntEditorSceneCommands.h"

#include "AntEditorCommandValues.h"
#include "AntEditorRunMode.h"
#include "AssetImporter.h"
#include "EditorContext.h"
#include "EditorSceneDocument.h"
#include "IO/AtomicFileWriter.h"
#include "Logging/Log.h"
#include "PrefabDocument.h"
#include "SceneComponent.h"
#include "SceneReflection.h"

#include <fstream>
#include <algorithm>
#include <array>
#include <iostream>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace Ant::Editor
{
    namespace
    {
        using namespace CommandJson;
        constexpr std::int64_t SceneCommandVersion = 1;
        using Id = Ant::Scene::SceneObjectId;

        struct Argument
        {
            std::string_view m_Name;
            std::string_view m_Type;
            bool m_Required = true;
        };
        struct CommandDescription
        {
            std::string_view m_Op;
            bool m_Edit;
            std::string_view m_Output;
            std::array<Argument, 3> m_Arguments;
        };
        constexpr std::array<Argument, 3> Arguments(Argument first = {}, Argument second = {}, Argument third = {})
        {
            return {first, second, third};
        }
        constexpr CommandDescription SceneCommands[] = {
            {"status", false, "state", {}},
            {"list", false, "actors", {}},
            {"types", false, "types", {}},
            {"managed-types", false, "types,diagnostic", {}},
            {"refresh-managed-types", false, "types,diagnostic", {}},
            {"assets", false, "assets", {}},
            {"references", false, "references", Arguments({"value","string",false})},
            {"paint-foliage", true, "placements", Arguments({"stroke","object"})},
            {"preview-pose", false, "clips,joints,seconds", Arguments({"target","object-id"},{"clip","string"},{"seconds","property-value"})},
            {"dependencies", false, "id,type,dependencies,users", Arguments({"asset","string"})},
            {"replace-references", true, "references", Arguments({"from","string"},{"to","string"})},
            {"repair-references", true, "from,to", Arguments({"from","string"},{"to","string"})},
            {"inspect", false, "type,properties", Arguments({"target", "object-id"})},
            {"inspect-managed", false, "id,type,displayName,fields,diagnostic", Arguments({"target", "object-id"})},
            {"inspect-prefab", false, "actor,asset,revision,mapping,overrides", Arguments({"target", "object-id"})},
            {"preview-prefab-refresh", false, "instanceRevision,templateRevision,templateFingerprint,differences,blockingError", Arguments({"target", "object-id"})},
            {"select", false, "op", Arguments({"target", "optional-object-id"})},
            {"root-component", false, "id", Arguments({"target", "object-id"}, {"as", "string", false})},
            {"create-actor", true, "id", Arguments({"label", "string"}, {"as", "string", false})},
            {"create-mesh-actor", true, "id", Arguments({"asset", "asset-reference"}, {"as", "string", false})},
            {"duplicate-actor", true, "id", Arguments({"target", "object-id"}, {"as", "string", false})},
            {"duplicate-actors", true, "ids", Arguments({"targets", "array"}, {"as", "array", false})},
            {"delete-actor", true, "op", Arguments({"target", "object-id"})},
            {"rename-actor", true, "op", Arguments({"target", "object-id"}, {"label", "string"})},
            {"add-component", true, "id", Arguments({"target", "object-id"}, {"type", "string"}, {"as", "string", false})},
            {"add-managed-component", true, "id", Arguments({"target", "object-id"}, {"type", "string"}, {"as", "string", false})},
            {"remove-component", true, "op", Arguments({"target", "object-id"})},
            {"reparent-component", true, "op", Arguments({"target", "object-id"}, {"parent", "optional-object-id"})},
            {"place-prefab", true, "id", Arguments({"asset", "asset-reference"}, {"as", "string", false})},
            {"refresh-prefab", true, "actor,asset,revision,mapping,overrides", Arguments({"target", "object-id"}, {"expectedTemplateFingerprint", "string", false})},
            {"revert-prefab-override", true, "op", Arguments({"target", "object-id"}, {"name", "string"})},
            {"set-transform", true, "op", Arguments({"target", "object-id"}, {"value", "object"})},
            {"set-transforms", true, "op", Arguments({"edits", "array"})},
            {"set-property", true, "op", Arguments({"target", "object-id"}, {"name", "string"}, {"value", "property-value"})},
            {"set-managed-field", true, "op", Arguments({"target", "object-id"}, {"field", "string"}, {"value", "property-value"})},
        };

        Json ArgumentSchema(std::string_view type)
        {
            if (type == "property-value")
                return Json::FromObject({});
            if (type == "optional-object-id")
                return Json::FromObject({{"type", Json::FromArray({Json::FromString("string"), Json::FromString("null")})},
                                         {"description", Json::FromString("SceneObjectId, $alias, $selected or null")}});
            if (type == "object-id")
                return Json::FromObject({{"type", Json::FromString("string")},
                                         {"description", Json::FromString("SceneObjectId, $alias, or $selected")}});
            if (type == "asset-reference")
                return Json::FromObject({{"type", Json::FromString("string")},
                                         {"description", Json::FromString("asset:// path or serialized persistent AssetReference")}});
            return Json::FromObject({{"type", Json::FromString(std::string(type))}});
        }

        Json CommandSchema()
        {
            Json::Array alternatives;
            Json::Array capabilities;
            for (const auto& command : SceneCommands)
            {
                const auto name = Json::FromString(std::string(command.m_Op));
                Json::Object properties{{"op", Json::FromObject({{"const", name}})}};
                Json::Array required{Json::FromString("op")};
                for (const auto& argument : command.m_Arguments)
                {
                    if (argument.m_Name.empty()) continue;
                    properties.emplace(argument.m_Name, ArgumentSchema(argument.m_Type));
                    if (argument.m_Required)
                        required.push_back(Json::FromString(std::string(argument.m_Name)));
                }
                alternatives.push_back(Json::FromObject({{"type", Json::FromString("object")},
                    {"additionalProperties", Json::FromBool(false)}, {"properties", Json::FromObject(std::move(properties))},
                    {"required", Json::FromArray(std::move(required))}}));
                capabilities.push_back(Json::FromObject({{"op", name}, {"undoable", Json::FromBool(command.m_Edit)},
                    {"writesDiskDirectly", Json::FromBool(false)}, {"output", Json::FromString(std::string(command.m_Output))}}));
            }
            const auto example = Ant::Json::Parse(R"({"version":2,"mode":"preview","commands":[{"op":"create-actor","label":"Door","as":"door"},{"op":"set-transform","target":"$door","value":{"location":[2,0,0]}}]})");
            return Json::FromObject({
                {"$schema", Json::FromString("https://json-schema.org/draft/2020-12/schema")},
                {"title", Json::FromString("AntEditor scene commands version 2")},
                {"type", Json::FromString("object")},
                {"additionalProperties", Json::FromBool(false)},
                {"required", Json::FromArray({Json::FromString("version"), Json::FromString("commands")})},
                {"properties", Json::FromObject({
                    {"version", Json::FromObject({{"const", Json::FromUInt64(2)}})},
                    {"mode", Json::FromObject({{"enum", Json::FromArray({Json::FromString("preview"), Json::FromString("commit")})}})},
                    {"scene", ArgumentSchema("string")},
                    {"save", ArgumentSchema("boolean")},
                    {"expectedDocumentVersion", ArgumentSchema("string")},
                    {"expectedDiskFingerprint", ArgumentSchema("string")},
                    {"commands", Json::FromObject({{"type", Json::FromString("array")},
                        {"items", Json::FromObject({{"oneOf", Json::FromArray(std::move(alternatives))}})}})},
                })},
                {"examples", Json::FromArray({example.GetValue()})},
                {"x-ant-capabilities", Json::FromArray(std::move(capabilities))},
                {"x-ant-error-codes", Json::FromArray({Json::FromString("invalid_arguments"), Json::FromString("project_open_failed"),
                    Json::FromString("scene_open_failed"), Json::FromString("precondition_required"), Json::FromString("version_conflict"),
                    Json::FromString("command_failed"), Json::FromString("rollback_failed"), Json::FromString("save_failed")})},
            });
        }

        const CommandDescription& ValidateV2Command(const Json& command)
        {
            const auto& op = String(Field(command, "op"));
            const auto descriptor = std::ranges::find(SceneCommands, op, &CommandDescription::m_Op);
            if (descriptor == std::end(SceneCommands))
                throw std::runtime_error("Unknown atomic scene command '" + op + "'");
            for (const auto& [key, value] : command.GetObject())
            {
                if (key == "op") continue;
                const auto argument = std::ranges::find(descriptor->m_Arguments, key, &Argument::m_Name);
                if (key.empty() || argument == descriptor->m_Arguments.end())
                    throw std::runtime_error("Unknown field '" + key + "'");
                const auto type = argument->m_Type;
                const bool valid = type == "property-value" ||
                    (type == "array" ? value.GetType() == JsonType::Array :
                     type == "object" ? value.GetType() == JsonType::Object :
                     (type == "optional-object-id" && value.IsNull()) || value.GetType() == JsonType::String);
                if (!valid)
                    throw std::runtime_error("Unexpected type for '" + key + "'");
            }
            for (const auto& argument : descriptor->m_Arguments)
                if (!argument.m_Name.empty() && argument.m_Required)
                    (void)Field(command, argument.m_Name);
            return *descriptor;
        }

        void Require(const Ant::Status& result)
        {
            if (!result) throw std::runtime_error(result.GetError());
        }

        Json IdValue(Id id) { return id.IsValid() ? Json::FromString(id.ToString()) : Json::Null(); }

        Json State(const EditorContext& context)
        {
            const auto& doc = context.GetDocument();
            return Json::FromObject({
                {"sceneId", Json::FromString(doc.GetSceneId().ToString())}, {"selectedActor", IdValue(doc.GetSelectedActorId())},
                {"path", doc.GetPath().empty() ? Json::Null() : Json::FromString(PathText(doc.GetPath()))},
                {"dirty", Json::FromBool(doc.IsDirty())}, {"canUndo", Json::FromBool(doc.CanUndo())},
                {"gameplayUpgradePending", Json::FromBool(doc.HasPendingGameplayUpgrade())},
                {"canRedo", Json::FromBool(doc.CanRedo())}, {"transactionActive", Json::FromBool(doc.IsTransactionActive())},
                {"actorCount", Json::FromUInt64(context.GetWorld().GetActorCount())}});
        }

        Json ListActors(const EditorContext& context)
        {
            Json::Array actors;
            context.GetWorld().ForEachActor([&](const Ant::Scene::Actor& actor)
            {
                Json::Array components;
                actor.ForEachComponent([&](const Ant::Scene::ActorComponent& component)
                {
                    const auto* node = Ant::Scene::TryGetSceneComponent(component);
                    const auto* parent = node != nullptr ? node->GetAttachParent() : nullptr;
                    components.push_back(Json::FromObject({{"id", IdValue(component.GetSceneObjectId())},
                        {"type", Json::FromString(Ant::Scene::GetComponentReflectionTypeName(component))},
                        {"parent", parent != nullptr ? IdValue(parent->GetSceneObjectId()) : Json::Null()}}));
                });
                const auto* root = actor.GetRootComponent();
                actors.push_back(Json::FromObject({{"id", IdValue(actor.GetSceneObjectId())},
                    {"type", Json::FromString(std::string(context.GetActorTypeCatalog().GetReflectedTypeName(actor)))},
                    {"label", Json::FromString(actor.GetDebugLabel())},
                    {"root", root != nullptr ? IdValue(root->GetSceneObjectId()) : Json::Null()},
                    {"components", Json::FromArray(std::move(components))}}));
            });
            return Json::FromArray(std::move(actors));
        }

        Json ListTypes(const EditorContext& context)
        {
            constexpr const char* kindNames[] = {"None", "Unsupported", "Bool", "Int64", "UInt64", "Float",
                "Double", "String", "Vector2", "Vector3", "Quaternion", "Transform", "LinearColor",
                "AssetReference", "SceneObjectReference"};
            Json::Array types;
            const auto& registry = context.GetTypeRegistry();
            for (const auto* type : registry.GetTypes())
            {
                Json::Array fields;
                for (const auto& info : type->GetProperties())
                    fields.push_back(Json::FromObject({
                        {"name", Json::FromString(info.GetName())},
                        {"type", Json::FromString(kindNames[static_cast<std::size_t>(info.GetValueType())])},
                        {"editable", Json::FromBool(info.HasFlag(Ant::Reflection::PropertyFlags::Editable) &&
                            info.HasFlag(Ant::Reflection::PropertyFlags::Serializable))}}));
                const auto* base = type->GetBaseType() ? registry.FindType(*type->GetBaseType()) : nullptr;
                types.push_back(Json::FromObject({{"name", Json::FromString(type->GetName())},
                    {"base", base ? Json::FromString(base->GetName()) : Json::Null()}, {"properties", Json::FromArray(std::move(fields))}}));
            }
            return Json::FromArray(std::move(types));
        }

        struct Target
        {
            const void* m_Object;
            const Ant::Reflection::TypeInfo* m_Type;
        };

        Target FindTarget(const EditorContext& context, Id id)
        {
            const auto& objects = context.GetWorld().GetSceneObjectRegistry();
            const auto actor = objects.ResolveActor(id, Ant::Reflection::TypeId::For<Ant::Scene::Actor>());
            if (actor.IsResolved()) return {actor.m_Actor, context.GetTypeRegistry().FindType(actor.m_ReflectedType)};
            const auto component = objects.ResolveComponent(id, {}, Ant::Reflection::TypeId::For<Ant::Scene::ActorComponent>());
            if (component.IsResolved()) return {component.m_Component, context.GetTypeRegistry().FindType(component.m_ReflectedType)};
            throw std::runtime_error("No reflected scene object with ID " + id.ToString());
        }

        class CommandBatch
        {
        public:
            explicit CommandBatch(EditorContext& context) : m_Context(context), m_Doc(context.GetDocument()) {}

            Json Execute(const std::string& op, const Json& command)
            {
                const auto previousScene = m_Doc.GetSceneId();
                Json::Object result{{"op", Json::FromString(op)}};
                if (op == "status" || op == "list" || op == "assets" || op == "types")
                {
                    CheckFields(command, {"op"});
                    if (op == "status") result.emplace("state", State(m_Context));
                    if (op == "list") result.emplace("actors", ListActors(m_Context));
                    if (op == "types") result.emplace("types", ListTypes(m_Context));
                    if (op == "assets")
                    {
                        Json::Array assets;
                        for (const auto& entry : m_Context.GetAssetBrowserModel().GetEntries())
                            assets.push_back(Json::FromObject({{"path", Json::FromString(entry.m_AssetPathText)},
                                {"type", Json::FromString(Ant::Asset::AssetTypeToString(entry.m_Type))}}));
                        result.emplace("assets", Json::FromArray(std::move(assets)));
                    }
                }
                else if (op=="tabs" || op=="open-tab" || op=="switch-tab" || op=="close-tab")
                {
                    if (op=="open-tab")
                    {
                        CheckFields(command,{"op","path"});
                        Require(m_Doc.OpenTab(ScenePath(command)));
                    }
                    else if (op=="tabs") CheckFields(command,{"op"});
                    else
                    {
                        CheckFields(command,{"op","scene"});
                        const auto id=Ant::Guid::Parse(String(Field(command,"scene")));
                        if (!id) throw std::runtime_error(id.GetError());
                        Require(op=="switch-tab"?m_Doc.SwitchTab(id.GetValue()):m_Doc.CloseTab(id.GetValue()));
                    }
                    Json::Array tabs;
                    for (const auto& tab:m_Doc.Tabs())
                        tabs.push_back(Json::FromObject({{"scene",Json::FromString(tab.m_Scene.ToString())},
                            {"path",Json::FromString(PathText(tab.m_Path))},{"active",Json::FromBool(tab.m_bActive)},
                            {"dirty",Json::FromBool(tab.m_bDirty)}}));
                    result.emplace("tabs",Json::FromArray(std::move(tabs)));
                }
                else if (op=="paint-foliage")
                {
                    CheckFields(command,{"op","stroke"});
                    const auto& spec=Field(command,"stroke");
                    CheckFields(spec,{"center","count","seed","species","radius","spacing","scale","yaw",
                                      "label","exclude","project","layers"});
                    using Type=Ant::Reflection::PropertyValueType;
                    const auto vector=[](const Json& value) {
                        return ReadProperty(Type::Vector3,value).AsVector3();
                    };
                    const auto integer=[&](const char* name) {
                        const auto n=Field(spec,name).ReadInt();
                        if (!n || n.GetValue()<0) throw std::runtime_error("invalid foliage integer");
                        return static_cast<std::uint32_t>(n.GetValue());
                    };
                    EditorSceneDocument::Brush brush;
                    brush.m_Center=vector(Field(spec,"center"));
                    brush.m_Count=integer("count");
                    brush.m_Seed=integer("seed");
                    brush.m_Species=integer("species");
                    if (const auto* label=OptionalField(spec,"label")) brush.m_Label=String(*label);
                    if (const auto* r=OptionalField(spec,"radius")) brush.m_Radius=ReadProperty(Type::Double,*r).AsDouble();
                    if (const auto* r=OptionalField(spec,"spacing")) brush.m_Spacing=ReadProperty(Type::Double,*r).AsDouble();
                    if (const auto* r=OptionalField(spec,"scale")) brush.m_Scale=ReadProperty(Type::Double,*r).AsDouble();
                    if (const auto* r=OptionalField(spec,"yaw")) brush.m_Yaw=ReadProperty(Type::Double,*r).AsDouble();
                    if (const auto* r=OptionalField(spec,"project"))
                    {
                        if (r->GetType()!=JsonType::Bool) throw std::runtime_error("project must be boolean");
                        brush.m_bProject=r->GetBool();
                    }
                    if (const auto* disks=OptionalField(spec,"exclude"))
                    {
                        if (disks->GetType()!=JsonType::Array) throw std::runtime_error("expected exclusion disks");
                        for (const auto& d:disks->GetArray()) brush.m_Exclude.push_back(vector(d));
                    }
                    const auto& layers=Field(spec,"layers");
                    if (layers.GetType()!=JsonType::Array) throw std::runtime_error("expected foliage layers");
                    for (const auto& layer:layers.GetArray())
                    {
                        CheckFields(layer,{"asset","distance"});
                        brush.m_Layers.push_back({String(Field(layer,"asset")),
                            ReadProperty(Type::Float,Field(layer,"distance")).AsFloat()});
                    }
                    std::vector<EditorSceneDocument::Placement> added;
                    Require(m_Doc.PaintFoliage(brush,added));
                    Json::Array points;
                    for (const auto& point:added)
                        points.push_back(Json::FromObject({{"id",Json::FromString(point.m_Id.ToString())},
                            {"seed",Json::FromUInt64(point.m_Seed)},{"transform",WriteProperty(
                                Ant::Reflection::PropertyValue::FromTransform(point.m_Transform))}}));
                    result.emplace("placements",Json::FromArray(std::move(points)));
                }
                else if (op=="preview-pose")
                {
                    CheckFields(command,{"op","target","clip","seconds"});
                    const auto& time=Field(command,"seconds");
                    const auto seconds=time.GetType()==JsonType::Number ? time.GetNumber() :
                        time.ReadInt()?static_cast<double>(time.ReadInt().GetValue()):-1;
                    auto sample=m_Doc.PreviewPose(ObjectId(Field(command,"target")),String(Field(command,"clip")),seconds);
                    if (!sample) throw std::runtime_error(sample.GetError());
                    Json::Array names;
                    for (const auto& clip:sample.GetValue().m_Clips) names.push_back(Json::FromString(clip));
                    result.emplace("clips",Json::FromArray(std::move(names)));
                    result.emplace("joints",Json::FromUInt64(sample.GetValue().m_Joints));
                    result.emplace("seconds",Json::FromDouble(sample.GetValue().m_Seconds));
                }
                else if (op=="dependencies")
                {
                    CheckFields(command,{"op","asset"});
                    const auto& registry=m_Context.GetAssetRegistry();
                    const auto path=Ant::Asset::AssetPath::Parse(String(Field(command,"asset")));
                    const auto* entry=path?registry.FindByPath(path.GetValue()):nullptr;
                    if (!entry) throw std::runtime_error("unknown project asset");
                    const auto describe=[](const auto& refs) {
                        Json::Array values;
                        for (const auto& ref:refs) values.push_back(Json::FromString(ref.GetPath()));
                        return Json::FromArray(std::move(values));
                    };
                    const auto uses=[&](const auto& ref) {
                        return ref.IsPersistent()? ref.GetId()==entry->m_Id : ref.GetAssetPath()==entry->m_Path;
                    };
                    Json::Array users;
                    for (const auto& row:m_Context.GetAssetBrowserModel().GetEntries())
                        if (std::ranges::any_of(registry.GetDependencies(row.m_Data.m_Path),uses))
                            users.push_back(Json::FromString(row.m_AssetPathText));
                    result.emplace("id",Json::FromString(entry->m_Id.ToString()));
                    result.emplace("type",Json::FromString(Ant::Asset::AssetTypeToString(entry->m_Type)));
                    result.emplace("dependencies",describe(registry.GetDependencies(entry->m_Path)));
                    result.emplace("users",Json::FromArray(std::move(users)));
                }
                else if (op=="references" || op=="replace-references")
                {
                    std::vector<EditorSceneDocument::Reference> refs;
                    if (op=="references")
                    {
                        CheckFields(command,{"op","value"});
                        const auto* value=OptionalField(command,"value");
                        auto found=m_Doc.FindReferences(value?String(*value):std::string{});
                        if (!found) throw std::runtime_error(found.GetError());
                        refs=std::move(found.GetValue());
                    }
                    else
                    {
                        CheckFields(command,{"op","from","to"});
                        Require(m_Doc.ReplaceReferences(String(Field(command,"from")),String(Field(command,"to")),refs));
                    }
                    Json::Array rows;
                    for (const auto& ref:refs)
                        rows.push_back(Json::FromObject({{"actor",Json::FromString(ref.m_Actor.ToString())},
                            {"label",Json::FromString(ref.m_Label)},{"target",Json::FromString(ref.m_Target.ToString())},
                            {"property",Json::FromString(ref.m_Field)},{"path",Json::FromString(ref.m_Path)},
                            {"id",Json::FromString(ref.m_Id)},{"asset",Json::FromBool(ref.m_Asset)},
                            {"missing",Json::FromBool(ref.m_Missing)}}));
                    result.emplace("references",Json::FromArray(std::move(rows)));
                }
                else if (op == "new" || op == "open" || op == "open-startup" || op == "reopen" || op == "recover")
                {
                    if (op == "open") CheckFields(command, {"op", "discard", "path"});
                    else CheckFields(command, {"op", "discard"});
                    bool discard = false;
                    if (const auto* field = OptionalField(command, "discard"))
                    {
                        if (field->GetType() != JsonType::Bool) throw std::runtime_error("discard must be a boolean");
                        discard = field->GetBool();
                    }
                    if (op == "new") Require(m_Doc.New(discard));
                    else if (op == "open") Require(m_Doc.Open(ScenePath(command), discard));
                    else if (op == "open-startup") Require(m_Doc.OpenStartup(discard));
                    else if (op == "reopen") Require(m_Doc.Reopen(discard));
                    else Require(m_Doc.Recover(discard));
                }
                else if (op == "save-as")
                {
                    CheckFields(command, {"op", "path"});
                    Require(m_Doc.SaveAs(ScenePath(command)));
                }
                else if (op == "begin-transaction" || op == "commit-transaction" || op == "cancel-transaction")
                {
                    CheckFields(command, {"op"});
                    if (op == "begin-transaction")
                    {
                        Require(m_Doc.BeginTransaction());
                        m_AliasesAtBegin = m_Aliases;
                    }
                    else if (op == "commit-transaction")
                    {
                        Require(m_Doc.CommitTransaction());
                        m_AliasesAtBegin.clear();
                    }
                    else
                    {
                        Require(m_Doc.CancelTransaction());
                        m_Aliases = std::move(m_AliasesAtBegin);
                    }
                }
                else if (op == "save" || op == "write-recovery" || op == "undo" || op == "redo")
                {
                    CheckFields(command, {"op"});
                    if (op == "save") Require(m_Doc.Save());
                    else if (op == "write-recovery") Require(m_Doc.WriteRecovery());
                    else if (op == "undo") Require(m_Doc.Undo());
                    else Require(m_Doc.Redo());
                }
                else if (op == "create-actor" || op == "duplicate-actor" || op == "create-mesh-actor" || op == "add-component")
                    Create(op, command, result);
                else if (op == "duplicate-actors") DuplicateActors(command, result);
                else if (op == "create-prefab" || op == "place-prefab" || op == "inspect-prefab" ||
                         op == "refresh-prefab" || op == "apply-prefab-override" || op == "revert-prefab-override")
                    Prefab(op, command, result);
                else if (op == "preview-prefab-refresh")
                {
                    CheckFields(command, {"op", "target"});
                    auto preview = m_Doc.PreviewPrefabRefresh(ObjectId(Field(command, "target")));
                    if (!preview) throw std::runtime_error(preview.GetError());
                    Json::Array items;
                    for (const auto& item : preview.GetValue().m_Items)
                        items.push_back(Json::FromObject({{"kind", Json::FromString(item.m_Kind)},
                            {"templateObject", IdValue(item.m_TemplateObject)}, {"instanceObject", IdValue(item.m_InstanceObject)},
                            {"field", Json::FromString(item.m_Field)}}));
                    result.emplace("instanceRevision", Json::FromUInt64(preview.GetValue().m_InstanceRevision));
                    result.emplace("templateRevision", Json::FromUInt64(preview.GetValue().m_TemplateRevision));
                    result.emplace("templateFingerprint", Json::FromString(preview.GetValue().m_TemplateFingerprint));
                    result.emplace("differences", Json::FromArray(std::move(items)));
                    result.emplace("blockingError", Json::FromString(preview.GetValue().m_BlockingError));
                }
                else if (op == "select" || op == "delete-actor" || op == "remove-component")
                {
                    CheckFields(command, {"op", "target"});
                    const auto& field = Field(command, "target");
                    if (op == "select") Require(m_Doc.SelectActor(field.IsNull() ? Id{} : ObjectId(field)));
                    else if (op == "delete-actor") Require(m_Doc.DeleteActor(ObjectId(field)));
                    else Require(m_Doc.RemoveComponent(ObjectId(field)));
                }
                else if (op == "rename-actor")
                {
                    CheckFields(command, {"op", "target", "label"});
                    Require(m_Doc.RenameActor(ObjectId(Field(command, "target")), String(Field(command, "label"))));
                }
                else if (op == "reparent-component")
                {
                    CheckFields(command, {"op", "target", "parent"});
                    const auto& parent = Field(command, "parent");
                    Require(m_Doc.ReparentComponent(ObjectId(Field(command, "target")), parent.IsNull() ? Id{} : ObjectId(parent)));
                }
                else if (op == "root-component")
                {
                    CheckFields(command, {"op", "target", "as"});
                    const auto alias = NewAlias(command);
                    const auto actor = m_Context.GetWorld().GetSceneObjectRegistry().ResolveActor(ObjectId(Field(command,"target")));
                    if (!actor.IsResolved() || !actor.m_Actor->GetRootComponent()) throw std::runtime_error("Target has no root component");
                    const auto id=actor.m_Actor->GetRootComponent()->GetSceneObjectId();
                    result.emplace("id",IdValue(id));
                    if (!alias.empty()) m_Aliases.emplace(alias,id);
                }
                else if (op == "set-transform")
                {
                    CheckFields(command, {"op", "target", "value"});
                    const Id id = ObjectId(Field(command, "target"));
                    const auto* actor = m_Context.GetWorld().GetSceneObjectRegistry().ResolveActor(id).m_Actor;
                    if (!actor) throw std::runtime_error("Target is not a live actor");
                    Require(m_Doc.SetTransform(id, ReadTransform(Field(command, "value"), actor->GetActorTransform())));
                }
                else if (op == "set-transforms")
                {
                    CheckFields(command, {"op", "edits"});
                    std::vector<EditorActorTransform> edits;
                    std::set<Id> ids;
                    const auto& group = Field(command, "edits");
                    if (group.GetType() != JsonType::Array)
                        throw std::runtime_error("edits must be an array");
                    for (const auto& edit : group.GetArray())
                    {
                        CheckFields(edit, {"target", "value"});
                        const auto id = ObjectId(Field(edit, "target"));
                        const auto* actor = m_Context.GetWorld().GetSceneObjectRegistry().ResolveActor(id).m_Actor;
                        if (!actor || !ids.insert(id).second)
                            throw std::runtime_error("each edit must target a distinct live actor");
                        edits.push_back({id, ReadTransform(Field(edit, "value"), actor->GetActorTransform())});
                    }
                    Require(m_Doc.SetTransforms(edits));
                }
                else if (op == "inspect" || op == "set-property") Property(op, command, result);
                else if (op == "managed-types" || op == "refresh-managed-types" || op == "inspect-managed" ||
                         op == "add-managed-component" || op == "set-managed-field")
                    Managed(op, command, result);
                else throw std::runtime_error("Unknown scene command '" + op + "'");
                if (previousScene != m_Doc.GetSceneId()) m_Aliases.clear();
                return Json::FromObject(std::move(result));
            }

        private:
            Id ObjectId(const Json& value) const
            {
                const auto& name = String(value);
                if (name == "$selected")
                {
                    const Id id = m_Doc.GetSelectedActorId();
                    if (!id.IsValid()) throw std::runtime_error("No actor is selected");
                    return id;
                }
                if (name.starts_with('$'))
                {
                    auto it = m_Aliases.find(name.substr(1));
                    if (it == m_Aliases.end()) throw std::runtime_error("Unknown object alias " + name);
                    return it->second;
                }
                auto id = Id::Parse(name);
                if (!id) throw std::runtime_error(id.GetError());
                return id.GetValue();
            }

            std::filesystem::path ScenePath(const Json& command) const
            {
                const auto& path = String(Field(command, "path"));
                if (!path.starts_with("asset://")) return Path(path);
                const auto asset = Ant::Asset::AssetPath::Parse(path);
                if (!asset) throw std::runtime_error(asset.GetError());
                const auto resolved = m_Context.GetProjectContext().ResolveAssetPath(asset.GetValue());
                if (!resolved.IsValid()) throw std::runtime_error(resolved.GetErrorMessage());
                return resolved.m_Path;
            }

            std::string ValidateNewAlias(const Json& value) const
            {
                auto alias = String(value);
                if (alias.empty() || alias == "selected" || alias.starts_with('$') || m_Aliases.contains(alias))
                    throw std::runtime_error("Expected a new alias (without a leading $, distinct from selected)");
                return alias;
            }

            std::string NewAlias(const Json& command) const
            {
                const auto* field = OptionalField(command, "as");
                return field ? ValidateNewAlias(*field) : std::string{};
            }

            void DuplicateActors(const Json& command, Json::Object& result)
            {
                CheckFields(command, {"op", "targets", "as"});
                const auto& targets = Field(command, "targets");
                if (targets.GetType() != JsonType::Array)
                    throw std::runtime_error("targets must be an array of actor IDs");
                std::vector<Id> ids;
                for (const auto& target : targets.GetArray())
                    ids.push_back(ObjectId(target));

                std::vector<std::string> aliases;
                if (const auto* names = OptionalField(command, "as"))
                {
                    if (names->GetType() != JsonType::Array || names->GetArray().size() != ids.size())
                        throw std::runtime_error("as must give one new alias per target");
                    std::set<std::string> distinct;
                    for (const auto& value : names->GetArray())
                    {
                        auto alias = ValidateNewAlias(value);
                        if (!distinct.insert(alias).second)
                            throw std::runtime_error("duplicate group aliases must be distinct");
                        aliases.push_back(std::move(alias));
                    }
                }
                std::vector<Id> copies;
                Require(m_Doc.DuplicateActors(ids, &copies));
                Json::Array output;
                for (std::size_t i = 0; i < copies.size(); ++i)
                {
                    if (!aliases.empty()) m_Aliases.emplace(std::move(aliases[i]), copies[i]);
                    output.push_back(IdValue(copies[i]));
                }
                result.emplace("ids", Json::FromArray(std::move(output)));
            }

            void Prefab(const std::string& op, const Json& command, Json::Object& result)
            {
                if (op == "create-prefab")
                {
                    CheckFields(command, {"op", "path", "target"});
                    const auto* target = OptionalField(command, "target");
                    Require(m_Doc.CreatePrefab(ScenePath(command), target ? ObjectId(*target) : m_Doc.GetSelectedActorId()));
                }
                else if (op == "place-prefab")
                {
                    CheckFields(command, {"op", "asset", "as"});
                    const auto alias = NewAlias(command);
                    const auto reference = Ant::Asset::AssetReference::Parse(String(Field(command, "asset")));
                    if (!reference)
                        throw std::runtime_error(reference.GetError());
                    Require(m_Doc.PlacePrefab(reference.GetValue()));
                    const auto actor = m_Doc.GetSelectedActorId();
                    result.emplace("id", IdValue(actor));
                    if (!alias.empty()) m_Aliases.emplace(alias, actor);
                }
                else
                {
                    const Id target = ObjectId(Field(command, "target"));
                    if (op == "refresh-prefab" || op == "inspect-prefab")
                    {
                        if (op == "refresh-prefab") CheckFields(command, {"op", "target", "expectedTemplateFingerprint"});
                        else CheckFields(command, {"op", "target"});
                        auto instance = m_Doc.GetPrefabInstance(target);
                        if (!instance) throw std::runtime_error("Target is not a prefab instance");
                        if (op == "refresh-prefab")
                        {
                            const auto* expected = OptionalField(command, "expectedTemplateFingerprint");
                            Require(m_Doc.RefreshPrefab(target, expected ? std::string_view(String(*expected)) : std::string_view{}));
                            instance = m_Doc.GetPrefabInstance(instance->m_Actor);
                        }
                        Json::Object mapping;
                        for (const auto& [from, to] : instance->m_Mapping)
                            mapping.emplace(from.ToString(), IdValue(to));
                        Json::Array overrides;
                        for (const auto& key : instance->m_Overrides)
                            overrides.push_back(Json::FromObject({
                                {"object", IdValue(key.m_TemplateObject)},
                                {"target", IdValue(instance->m_Mapping.at(key.m_TemplateObject))},
                                {"name", Json::FromString(key.m_Property)},
                            }));
                        result.emplace("actor", IdValue(instance->m_Actor));
                        result.emplace("asset", Json::FromString(instance->m_Asset.ToSerializedString()));
                        result.emplace("revision", Json::FromUInt64(instance->m_Revision));
                        result.emplace("mapping", Json::FromObject(std::move(mapping)));
                        result.emplace("overrides", Json::FromArray(std::move(overrides)));
                    }
                    else
                    {
                        CheckFields(command, {"op", "target", "name"});
                        const auto& name = String(Field(command, "name"));
                        if (op == "apply-prefab-override") Require(m_Doc.ApplyPrefabOverride(target, name));
                        else Require(m_Doc.RevertPrefabOverride(target, name));
                    }
                }
            }

            void Create(const std::string& op, const Json& command, Json::Object& result)
            {
                const auto alias = NewAlias(command);
                Id created;
                if (op == "create-actor")
                {
                    CheckFields(command, {"op", "label", "as"});
                    Require(m_Doc.CreateActor(String(Field(command, "label"))));
                }
                else if (op == "duplicate-actor")
                {
                    CheckFields(command, {"op", "target", "as"});
                    Require(m_Doc.DuplicateActor(ObjectId(Field(command, "target"))));
                }
                else if (op == "create-mesh-actor")
                {
                    CheckFields(command, {"op", "asset", "as"});
                    const auto ref = Ant::Asset::AssetReference::Parse(String(Field(command, "asset")));
                    if (!ref) throw std::runtime_error(ref.GetError());
                    Require(m_Doc.CreateMeshActor(ref.GetValue()));
                }
                else
                {
                    CheckFields(command, {"op", "target", "type", "as"});
                    const Id ownerId = ObjectId(Field(command, "target"));
                    const auto& objects = m_Context.GetWorld().GetSceneObjectRegistry();
                    const auto* owner = objects.ResolveActor(ownerId).m_Actor;
                    if (!owner) throw std::runtime_error("Component owner is not a live actor");
                    std::set<Id> prior;
                    owner->ForEachComponent([&](const Ant::Scene::ActorComponent& c){ prior.insert(c.GetSceneObjectId()); });
                    const auto& type = String(Field(command, "type"));
                    Require(m_Doc.AddComponent(ownerId, type));
                    owner = objects.ResolveActor(ownerId).m_Actor;
                    if (owner) owner->ForEachComponent([&](const Ant::Scene::ActorComponent& c)
                    {
                        if (!prior.contains(c.GetSceneObjectId()) && Ant::Scene::GetComponentReflectionTypeName(c) == type)
                            created = c.GetSceneObjectId();
                    });
                }
                if (op != "add-component") created = m_Doc.GetSelectedActorId();
                if (!created.IsValid()) throw std::runtime_error("Created object has no published ID");
                result.emplace("id", IdValue(created));
                if (!alias.empty()) m_Aliases.emplace(alias, created);
            }

            void Managed(const std::string& op, const Json& command, Json::Object& result)
            {
                using namespace Ant::Script;
                if (op == "managed-types" || op == "refresh-managed-types")
                {
                    CheckFields(command, {"op"});
                    if (op == "refresh-managed-types")
                        (void)m_Context.RefreshManagedComponentSchema();
                    else
                        m_Context.EnsureManagedComponentSchema();
                    Json::Array types;
                    for (const auto& type : m_Context.GetManagedComponentSchema().m_Types)
                    {
                        Json::Array fields;
                        for (const auto& field : type.m_Fields)
                            fields.push_back(Json::FromObject({{"id", Json::FromString(field.m_Id)},
                                {"displayName", Json::FromString(field.m_DisplayName)},
                                {"kind", Json::FromString(std::string(ManagedFieldKindName(field.m_Kind)))},
                                {"default", WriteManagedFieldValue(field.m_Default)}}));
                        types.push_back(Json::FromObject({{"id", Json::FromString(type.m_Id)},
                            {"displayName", Json::FromString(type.m_DisplayName)},
                            {"clrType", Json::FromString(type.m_ClrType)}, {"legacy", Json::FromBool(type.m_bLegacy)},
                            {"fields", Json::FromArray(std::move(fields))}}));
                    }
                    result.emplace("types", Json::FromArray(std::move(types)));
                    result.emplace("diagnostic", Json::FromString(m_Context.GetManagedComponentSchemaDiagnostic()));
                    return;
                }
                if (op == "add-managed-component")
                {
                    CheckFields(command, {"op", "target", "type", "as"});
                    const auto alias = NewAlias(command);
                    auto id = m_Doc.AddManagedComponent(ObjectId(Field(command, "target")), String(Field(command, "type")));
                    if (!id) throw std::runtime_error(id.GetError());
                    result.emplace("id", IdValue(id.GetValue()));
                    if (!alias.empty()) m_Aliases.emplace(alias, id.GetValue());
                    return;
                }

                CheckFields(command, op == "inspect-managed" ? std::initializer_list<std::string_view>{"op", "target"} :
                    std::initializer_list<std::string_view>{"op", "target", "field", "value"});
                m_Context.EnsureManagedComponentSchema();
                const auto id = ObjectId(Field(command, "target"));
                const auto component = m_Context.InspectManagedComponent(id);
                if (!component)
                    throw std::runtime_error("No managed component with ID " + id.ToString());
                const auto& schema = m_Context.GetManagedComponentSchema();
                const auto* type = schema.FindType(component->m_Type);
                if (!type)
                    type = schema.FindClrType(component->m_Type);
                if (op == "set-managed-field")
                {
                    const auto& fieldId = String(Field(command, "field"));
                    const auto* field = type ? type->FindField(fieldId) : nullptr;
                    if (!field)
                        throw std::runtime_error("Managed field " + fieldId + " is unavailable for " + component->m_Type +
                            ". Refresh managed types after restoring its C# declaration.");
                    const auto& json = Field(command, "value");
                    const auto value = field->m_Kind == ManagedFieldKind::Actor && !json.IsNull()
                        ? Ant::Reflection::PropertyValue::FromSceneObjectReference(ObjectId(json))
                        : ReadManagedFieldValue(field->m_Kind, json);
                    Require(m_Doc.SetManagedField(id, fieldId, value));
                    return;
                }

                std::string diagnostic = m_Context.GetManagedComponentSchemaDiagnostic();
                if (!type)
                {
                    if (!diagnostic.empty()) diagnostic += " ";
                    diagnostic += "Type " + component->m_Type + " is missing. Restore its C# declaration and refresh managed types.";
                }
                Json::Array fields;
                if (type)
                {
                    for (const auto& field : type->m_Fields)
                    {
                        Json value = Json::Null();
                        std::string fieldError;
                        try
                        {
                            const auto property = component->GetFieldValue(field);
                            value = WriteManagedFieldValue(property);
                            ValidateManagedFieldValue(field.m_Kind, property);
                        }
                        catch (const std::exception& error)
                        {
                            fieldError = error.what();
                        }
                        const auto stored = std::ranges::find(component->m_Fields, field.m_Id, &ManagedAuthoredField::m_Field);
                        fields.push_back(Json::FromObject({{"id", Json::FromString(field.m_Id)},
                            {"displayName", Json::FromString(field.m_DisplayName)},
                            {"kind", Json::FromString(std::string(ManagedFieldKindName(field.m_Kind)))},
                            {"component", stored == component->m_Fields.end() ? Json::Null() : IdValue(stored->m_Id)},
                            {"default", WriteManagedFieldValue(field.m_Default)}, {"value", std::move(value)},
                            {"diagnostic", Json::FromString(std::move(fieldError))}}));
                    }
                }
                for (const auto& field : component->m_Fields)
                {
                    if (type && type->FindField(field.m_Field)) continue;
                    fields.push_back(Json::FromObject({{"id", Json::FromString(field.m_Field)},
                        {"component", IdValue(field.m_Id)}, {"value", WriteManagedFieldValue(field.m_Value)},
                        {"diagnostic", Json::FromString("Stored field has no matching declaration")}}));
                }
                result.emplace("id", IdValue(id));
                result.emplace("type", Json::FromString(component->m_Type));
                result.emplace("displayName", Json::FromString(type ? type->m_DisplayName : component->m_Type));
                result.emplace("fields", Json::FromArray(std::move(fields)));
                result.emplace("legacyArguments", Json::FromString(component->m_LegacyArguments));
                result.emplace("diagnostic", Json::FromString(std::move(diagnostic)));
            }

            void Property(const std::string& op, const Json& command, Json::Object& result)
            {
                const Id id = ObjectId(Field(command, "target"));
                const auto target = FindTarget(m_Context, id);
                const auto& registry = m_Context.GetTypeRegistry();
                if (!target.m_Type) throw std::runtime_error("Target type is unavailable");
                if (op == "inspect")
                {
                    CheckFields(command, {"op", "target"});
                    Json::Object properties;
                    for (auto* type = target.m_Type; type != nullptr; type = type->GetBaseType() ? registry.FindType(*type->GetBaseType()) : nullptr)
                    {
                        for (const auto& info : type->GetProperties())
                        {
                            const auto value = info.GetValue(target.m_Object);
                            if (value.m_bSuccess) properties.try_emplace(info.GetName(), WriteProperty(value.m_Value));
                        }
                    }
                    result.emplace("type", Json::FromString(target.m_Type->GetName()));
                    result.emplace("properties", Json::FromObject(std::move(properties)));
                }
                else
                {
                    CheckFields(command, {"op", "target", "name", "value"});
                    const auto& name = String(Field(command, "name"));
                    const auto* property = target.m_Type->FindPropertyRecursive(registry, name);
                    if (!property) throw std::runtime_error("Unknown reflected property '" + name + "'");
                    const auto& value = Field(command, "value");
                    if (property->GetValueType() == Ant::Reflection::PropertyValueType::SceneObjectReference && !value.IsNull())
                        Require(m_Doc.SetProperty(id, name, Ant::Reflection::PropertyValue::FromSceneObjectReference(ObjectId(value))));
                    else Require(m_Doc.SetProperty(id, name, ReadProperty(property->GetValueType(), value)));
                }
            }

            EditorContext& m_Context;
            EditorSceneDocument& m_Doc;
            std::map<std::string, Id, std::less<>> m_Aliases;
            std::map<std::string, Id, std::less<>> m_AliasesAtBegin;
        };

        Json ReadCommands(const AntEditorRunMode& mode)
        {
            if (!mode.m_ErrorMessage.empty()) throw std::runtime_error(mode.m_ErrorMessage);
            std::ifstream input(Path(*mode.m_SceneCommands), std::ios::binary);
            if (!input) throw std::runtime_error("Cannot open command file " + *mode.m_SceneCommands);
            const std::string bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
            if (input.bad()) throw std::runtime_error("Cannot read command file " + *mode.m_SceneCommands);
            std::string_view text(bytes);
            if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
            auto parsed = Ant::Json::Parse(text, *mode.m_SceneCommands);
            if (!parsed)
            {
                const auto& error = parsed.GetError();
                throw std::runtime_error("Line " + std::to_string(error.m_Line) + ", column " +
                    std::to_string(error.m_Column) + ": " + error.m_Message);
            }
            if (const auto* version = OptionalField(parsed.GetValue(), "version"))
            {
                const auto value = version->ReadInt();
                if (!value || (value.GetValue() != SceneCommandVersion && value.GetValue() != 2))
                    throw std::runtime_error("Unsupported scene command protocol version");
                if (value.GetValue() == 2)
                    return std::move(parsed.GetValue());
            }
            CheckFields(parsed.GetValue(), {"version", "commands"});
            if (Field(parsed.GetValue(), "commands").GetType() != JsonType::Array)
                throw std::runtime_error("commands must be an array");
            return std::move(parsed.GetValue());
        }

        std::string Fingerprint(std::string_view text)
        {
            return Ant::IO::AtomicFileWriter::ComputeFingerprint(text).ToHexString();
        }

        std::string ReadDiskFingerprint(const std::filesystem::path& path)
        {
            if (path.empty()) return "missing";
            std::error_code error;
            const bool exists = std::filesystem::exists(path, error);
            if (error) throw std::runtime_error(error.message());
            if (!exists) return "missing";
            const auto bytes = Ant::Asset::ReadAssetSourceFile(path);
            if (!bytes) throw std::runtime_error(bytes.GetError());
            return Fingerprint(bytes.GetValue());
        }

        using RecordSet = std::map<std::string, std::pair<std::string, std::set<std::string>>,
                                   std::less<>>;

        RecordSet DescribeRecords(std::string_view text)
        {
            const auto parsed = Ant::Json::Parse(text);
            if (!parsed) throw std::runtime_error("could not read canonical scene records");
            const auto& doc = parsed.GetValue();
            RecordSet records;
            const auto insert = [&](const Json& row, bool actor) {
                auto object = row.GetObject();
                if (actor) object.erase("Components");
                const auto& id = String(Field(row, "Id"));
                auto& [bytes, assets] = records[id];
                auto encoded = Ant::Json::TryWrite(Json::FromObject(std::move(object)), false);
                if (!encoded) throw std::runtime_error("could not encode canonical record");
                bytes = std::move(encoded.GetValue());
                for (const auto& property : Field(row, "Properties").GetArray())
                    if (String(Field(property, "Type")) == "AssetReference")
                        if (const auto& value = Field(property, "Value"); value.GetType() == JsonType::String && !value.GetString().empty())
                            assets.insert(value.GetString());
            };
            for (const auto& actor : Field(doc, "Actors").GetArray())
            {
                insert(actor, true);
                for (const auto& component : Field(actor, "Components").GetArray())
                    insert(component, false);
            }
            if (const auto* instances = OptionalField(doc, "PrefabInstances"))
                for (const auto& instance : instances->GetArray())
                {
                    auto encoded = Ant::Json::TryWrite(instance, false);
                    if (!encoded) throw std::runtime_error("could not encode prefab instance record");
                    auto& [actor, assets] = records.at(String(Field(instance, "Actor")));
                    actor += encoded.GetValue();
                    assets.insert(String(Field(instance, "Asset")));
                }
            return records;
        }

        Json DescribeChanges(std::string_view before, std::string_view after,
                             const std::filesystem::path& file, bool save)
        {
            const auto previous = DescribeRecords(before);
            const auto next = DescribeRecords(after);
            Json::Array objects;
            std::set<std::string> assets;
            const auto change = [&](const auto& record, std::string kind) {
                objects.push_back(Json::FromObject({{"id", Json::FromString(record.first)},
                    {"change", Json::FromString(std::move(kind))}}));
                assets.insert(record.second.second.begin(), record.second.second.end());
            };
            for (const auto& record : previous)
            {
                const auto match = next.find(record.first);
                if (match == next.end()) change(record, "removed");
                else if (record.second != match->second)
                {
                    assets.insert(match->second.second.begin(), match->second.second.end());
                    change(record, "modified");
                }
            }
            for (const auto& record : next)
                if (!previous.contains(record.first)) change(record, "added");
            Json::Array assetChanges;
            for (const auto& asset : assets) assetChanges.push_back(Json::FromString(asset));
            Json::Array files;
            if (save) files.push_back(Json::FromString(PathText(file)));
            return Json::FromObject({{"objects", Json::FromArray(std::move(objects))},
                {"assets", Json::FromArray(std::move(assetChanges))}, {"files", Json::FromArray(std::move(files))}});
        }

        int RunV2(const AntEditorRunMode& mode, const Json& script)
        {
            EditorContext context;
            auto& doc = context.GetDocument();
            Json::Object report{{"version", Json::FromInt64(2)}};
            Json::Array results;
            std::string_view code = "invalid_arguments";
            std::size_t index = 0;
            bool insideCommands = false;
            int exitCode = 4;
            try
            {
                CheckFields(script, {"version", "commands", "mode", "scene", "save", "expectedDocumentVersion", "expectedDiskFingerprint"});
                const auto* modeField = OptionalField(script, "mode");
                const auto execution = modeField ? String(*modeField) : "preview";
                const bool preview = execution == "preview";
                if (!preview && execution != "commit") throw std::runtime_error("mode must be preview or commit");
                report.emplace("mode", Json::FromString(execution));
                const auto* saveField = OptionalField(script, "save");
                if (saveField && saveField->GetType() != JsonType::Bool)
                    throw std::runtime_error("save must be a boolean");
                const bool save = saveField && saveField->GetBool();
                const auto& commands = Field(script, "commands");
                if (commands.GetType() != JsonType::Array) throw std::runtime_error("commands must be an array");
                bool edits = false;
                insideCommands = true;
                for (const auto& command : commands.GetArray())
                {
                    edits |= ValidateV2Command(command).m_Edit;
                    ++index;
                }
                index = 0;
                insideCommands = false;
                const auto* documentVersion = OptionalField(script, "expectedDocumentVersion");
                const auto* diskFingerprint = OptionalField(script, "expectedDiskFingerprint");
                if (!preview && (edits || save) && (!documentVersion || !diskFingerprint))
                {
                    code = "precondition_required";
                    throw std::runtime_error("commit requires expectedDocumentVersion and expectedDiskFingerprint from preview");
                }
                if (documentVersion) (void)String(*documentVersion);
                if (diskFingerprint) (void)String(*diskFingerprint);
                code = "project_open_failed";
                const auto project = context.OpenProject(Path(mode.m_ProjectFile));
                if (!project.IsValid()) throw std::runtime_error(project.GetErrorMessage());
                code = "scene_open_failed";
                const auto* repair=!commands.GetArray().empty() &&
                    String(Field(commands.GetArray().front(),"op"))=="repair-references" ?
                    &commands.GetArray().front() : nullptr;
                if (repair && !OptionalField(script,"scene"))
                    throw std::runtime_error("reference repair needs an explicit scene");
                std::string beforeRepair;
                if (const auto* scene = OptionalField(script, "scene"))
                {
                    const auto& name = String(*scene);
                    auto path = Path(name);
                    if (name.starts_with("asset://"))
                    {
                        const auto logical = Ant::Asset::AssetPath::Parse(name);
                        if (!logical) throw std::runtime_error(logical.GetError());
                        const auto resolved = context.GetProjectContext().ResolveAssetPath(logical.GetValue());
                        if (!resolved.IsValid()) throw std::runtime_error(resolved.GetErrorMessage());
                        path = resolved.m_Path;
                    }
                    if (repair)
                        Require(doc.OpenRepaired(path,String(Field(*repair,"from")),String(Field(*repair,"to")),beforeRepair));
                    else Require(doc.Open(path));
                }
                else Require(doc.OpenStartup());
                if (save && doc.GetPath().empty())
                    throw std::runtime_error("atomic save requires a scene with an existing path");
                auto original = doc.GetCanonicalScene();
                if (!original) throw std::runtime_error(original.GetError());
                if (repair) original.GetValue()=std::move(beforeRepair);
                const auto revision = Fingerprint(original.GetValue());
                const auto disk = ReadDiskFingerprint(doc.GetPath());
                report.emplace("documentVersion", Json::FromString(revision));
                report.emplace("diskFingerprint", Json::FromString(disk));
                report.emplace("state", State(context));
                code = "version_conflict";
                if (disk != doc.GetOpenedDiskFingerprint() || (documentVersion && String(*documentVersion) != revision) ||
                    (diskFingerprint && String(*diskFingerprint) != disk))
                    throw std::runtime_error("scene versions changed; preview against the current document");

                code = "command_failed";
                CommandBatch batch(context);
                Require(doc.BeginTransaction());
                insideCommands = true;
                for (const auto& command : commands.GetArray())
                {
                    if (&command==repair)
                        results.push_back(command);
                    else
                        results.push_back(batch.Execute(String(Field(command, "op")), command));
                    ++index;
                }
                insideCommands = false;
                auto candidate = doc.GetCanonicalScene();
                if (!candidate) throw std::runtime_error(candidate.GetError());
                auto changes = DescribeChanges(original.GetValue(), candidate.GetValue(), doc.GetPath(), save);
                code = "version_conflict";
                if (const auto current = ReadDiskFingerprint(doc.GetPath()); current != disk)
                {
                    report.insert_or_assign("diskFingerprint", Json::FromString(current));
                    throw std::runtime_error("the scene changed on disk during the transaction");
                }
                if (preview)
                {
                    code = "rollback_failed";
                    Require(doc.CancelTransaction());
                    report.emplace("newIdsProvisional", Json::FromBool(true));
                }
                else
                {
                    code = "command_failed";
                    Require(doc.CommitTransaction());
                    if (save)
                    {
                        code = "save_failed";
                        const auto saved = doc.Save();
                        if (!saved)
                        {
                            const auto current = ReadDiskFingerprint(doc.GetPath());
                            if (current != disk)
                            {
                                code = "version_conflict";
                                report.insert_or_assign("diskFingerprint", Json::FromString(current));
                            }
                            Require(saved);
                        }
                    }
                    report.insert_or_assign("diskFingerprint", Json::FromString(doc.GetOpenedDiskFingerprint()));
                    report.insert_or_assign("documentVersion", Json::FromString(Fingerprint(candidate.GetValue())));
                }
                report.insert_or_assign("state", State(context));
                report.emplace("ok", Json::FromBool(true));
                report.emplace("changes", std::move(changes));
                exitCode = 0;
            }
            catch (const std::exception& failed)
            {
                std::string message = failed.what();
                if (doc.IsTransactionActive())
                {
                    const auto canceled = doc.CancelTransaction();
                    if (!canceled)
                    {
                        code = "rollback_failed";
                        message += ". " + canceled.GetError();
                    }
                }
                Json::Object error{{"code", Json::FromString(std::string(code))},
                    {"message", Json::FromString(std::move(message))}};
                if (insideCommands) error.emplace("index", Json::FromUInt64(index));
                report.emplace("error", Json::FromObject(std::move(error)));
                report.emplace("ok", Json::FromBool(false));
                results.clear();
            }
            report.emplace("results", Json::FromArray(std::move(results)));
            const auto encoded = Ant::Json::TryWrite(Json::FromObject(std::move(report)), false);
            if (!encoded) return 5;
            std::cout << encoded.GetValue() << '\n';
            return exitCode;
        }
    }

    int PrintSceneCommandSchema()
    {
        const auto output = Ant::Json::TryWrite(CommandSchema(), true);
        if (!output) return 5;
        std::cout << output.GetValue() << '\n';
        return 0;
    }

    int RunViewportPlaySmoke(const AntEditorRunMode& mode)
    {
        using namespace CommandJson;
        Ant::Core::Logger::Get().ClearSinks();
        Json::Object report;
        int exitCode = 1;
        try
        {
            if (!mode.m_ErrorMessage.empty() || mode.m_SceneCommands || mode.m_PlaySmokeScene ||
                mode.m_bSmokeRender || mode.m_bSmokeResize || !mode.m_LogCommands.empty())
                throw std::runtime_error("--smoke-play-viewport requires its own --project invocation");
            EditorContext context;
            const auto opened = context.OpenProject(Path(mode.m_ProjectFile));
            if (!opened.IsValid()) throw std::runtime_error(opened.GetErrorMessage());
            auto& document = context.GetDocument();
            Require(document.OpenStartup());
            const auto scenePath = document.GetPath();
            const auto savedHash = document.GetOpenedDiskFingerprint();
            Require(document.CreateActor("Unsaved managed Play fixture"));
            const auto authoredId = document.GetSelectedActorId();
            const auto authored = document.GetCanonicalScene();
            if (!authored || !document.IsDirty()) throw std::runtime_error("the test edit must remain unsaved");

            const auto requireManaged = [&]() {
                auto state = context.GetPlayManagedState();
                if (!state || state->m_Assembly.empty() || state->m_ComponentCount == 0)
                    throw std::runtime_error("viewport Play did not bind the source project's managed build");
                return std::move(*state);
            };
            constexpr double step = 1.0 / 60.0;
            Require(context.Play());
            const auto initial = requireManaged();
            if (&context.GetViewportWorld() == &context.GetWorld() ||
                !context.GetViewportWorld().GetSceneObjectRegistry().ResolveActor(authoredId).IsResolved())
                throw std::runtime_error("viewport Play did not clone the unsaved actor");
            Require(context.TickPlay(step));
            const auto running = requireManaged();
            if (running.m_Steps != initial.m_Steps + 1)
                throw std::runtime_error("the managed Play world did not tick");
            context.PausePlay(true);
            Require(context.TickPlay(step * 4));
            const auto paused = requireManaged();
            if (paused.m_Steps != running.m_Steps || !context.IsPlayPaused())
                throw std::runtime_error("managed Play advanced while paused");
            context.StepPlay();
            Require(context.TickPlay(step * 4));
            const auto stepped = requireManaged();
            if (stepped.m_Steps != paused.m_Steps + 1 || !context.IsPlayPaused())
                throw std::runtime_error("managed Play did not single-step while paused");
            context.PausePlay(false);
            Require(context.TickPlay(step));
            const auto resumed = requireManaged();
            if (resumed.m_Steps != stepped.m_Steps + 1 || context.IsPlayPaused())
                throw std::runtime_error("managed Play did not resume after single-step");
            context.StopPlay();
            Require(context.TickPlay(0));

            Require(context.Play());
            const auto repeated = requireManaged();
            if (!repeated.m_bCacheHit || repeated.m_Assembly != initial.m_Assembly)
                throw std::runtime_error("repeated viewport Play did not reuse its managed build inputs");
            Require(context.TickPlay(step));
            context.StopPlay();
            Require(context.TickPlay(0));
            const auto after = document.GetCanonicalScene();
            if (context.IsPlaying() || &context.GetViewportWorld() != &context.GetWorld() ||
                !after || after.GetValue() != authored.GetValue() || document.GetSelectedActorId() != authoredId ||
                !document.IsDirty() || !document.CanUndo() || ReadDiskFingerprint(scenePath) != savedHash)
                throw std::runtime_error("viewport Play changed the editable document, selection or disk savepoint");

            report.emplace("ok", Json::FromBool(true));
            report.emplace("assembly", Json::FromString(PathText(initial.m_Assembly)));
            const auto schemaBuild = context.GetManagedSchemaBuildCacheHit();
            report.emplace("schemaBuildCacheHit", schemaBuild ? Json::FromBool(*schemaBuild) : Json::Null());
            report.emplace("initialCacheHit", Json::FromBool(initial.m_bCacheHit));
            report.emplace("repeatedCacheHit", Json::FromBool(repeated.m_bCacheHit));
            report.emplace("managedComponents", Json::FromUInt64(initial.m_ComponentCount));
            report.emplace("runningSteps", Json::FromUInt64(running.m_Steps));
            report.emplace("pausedSteps", Json::FromUInt64(paused.m_Steps));
            report.emplace("singleStep", Json::FromUInt64(stepped.m_Steps));
            report.emplace("resumedSteps", Json::FromUInt64(resumed.m_Steps));
            report.emplace("documentUnchanged", Json::FromBool(true));
            exitCode = 0;
        }
        catch (const std::exception& error)
        {
            report.emplace("ok", Json::FromBool(false));
            report.emplace("error", Json::FromString(error.what()));
        }
        std::cout << Ant::Json::Write(Json::FromObject(std::move(report)), false) << '\n';
        return exitCode;
    }

    int RunSceneCommands(const AntEditorRunMode& mode)
    {
        using namespace CommandJson;
        Ant::Core::Logger::Get().ClearSinks();
        Json::Object report;
        report.emplace("version", Json::FromInt64(SceneCommandVersion));
        Json::Array results;
        std::string phase = "input";
        std::string op;
        std::size_t index = 0;
        int failureCode = 2;
        try
        {
            const auto script = ReadCommands(mode);
            if (const auto* version = OptionalField(script, "version"); version && version->ReadInt().GetValue() == 2)
                return RunV2(mode, script);
            phase = "project";
            failureCode = 3;
            EditorContext context;
            const auto project = context.OpenProject(Path(mode.m_ProjectFile));
            if (!project.IsValid()) throw std::runtime_error(project.GetErrorMessage());
            phase = "startup";
            Require(context.GetDocument().OpenStartup());
            phase = "command";
            failureCode = 4;
            CommandBatch batch(context);
            try
            {
                for (const auto& command : Field(script, "commands").GetArray())
                {
                    op.clear();
                    op = String(Field(command, "op"));
                    results.push_back(batch.Execute(op, command));
                    ++index;
                }
                if (context.GetDocument().IsTransactionActive())
                {
                    op = "end-of-batch";
                    throw std::runtime_error("Batch ended with an open transaction");
                }
            }
            catch (const std::exception& error)
            {
                if (context.GetDocument().IsTransactionActive())
                {
                    const auto canceled = context.GetDocument().CancelTransaction();
                    report.emplace("transactionCanceled", Json::FromBool(static_cast<bool>(canceled)));
                    if (!canceled)
                    {
                        report.emplace("state", State(context));
                        throw std::runtime_error(std::string(error.what()) + ". Transaction rollback failed: " + canceled.GetError());
                    }
                }
                report.emplace("state", State(context));
                throw;
            }
            report.emplace("state", State(context));
            report.emplace("ok", Json::FromBool(true));
            failureCode = 0;
        }
        catch (const std::exception& ex)
        {
            Json::Object error{{"phase", Json::FromString(phase)}, {"message", Json::FromString(ex.what())}};
            if (phase == "command")
            {
                error.emplace("index", Json::FromUInt64(index));
                if (!op.empty()) error.emplace("op", Json::FromString(op));
            }
            report.emplace("error", Json::FromObject(std::move(error)));
            report.emplace("ok", Json::FromBool(false));
        }
        report.emplace("results", Json::FromArray(std::move(results)));
        auto output = Ant::Json::TryWrite(Json::FromObject(std::move(report)), false);
        if (!output)
        {
            std::cout << R"({"version":1,"ok":false,"error":{"phase":"output","message":"Could not encode response"},"results":[]})" << '\n';
            return 5;
        }
        std::cout << output.GetValue() << '\n';
        return failureCode;
    }
}
