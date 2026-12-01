#include "AntEditorSceneCommands.h"

#include "AntEditorCommandValues.h"
#include "AntEditorRunMode.h"
#include "EditorContext.h"
#include "EditorSceneDocument.h"
#include "Logging/Log.h"
#include "PrefabDocument.h"
#include "SceneComponent.h"
#include "SceneReflection.h"

#include <fstream>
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
                if (op == "status" || op == "list" || op == "assets")
                {
                    CheckFields(command, {"op"});
                    if (op == "status") result.emplace("state", State(m_Context));
                    if (op == "list") result.emplace("actors", ListActors(m_Context));
                    if (op == "assets")
                    {
                        Json::Array assets;
                        for (const auto& entry : m_Context.GetAssetBrowserModel().GetEntries())
                            assets.push_back(Json::FromObject({{"path", Json::FromString(entry.m_AssetPathText)},
                                {"type", Json::FromString(Ant::Asset::AssetTypeToString(entry.m_Type))}}));
                        result.emplace("assets", Json::FromArray(std::move(assets)));
                    }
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
                else if (op == "create-prefab" || op == "place-prefab" || op == "inspect-prefab" ||
                         op == "refresh-prefab" || op == "apply-prefab-override" || op == "revert-prefab-override")
                    Prefab(op, command, result);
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
                else if (op == "inspect" || op == "set-property") Property(op, command, result);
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

            std::string NewAlias(const Json& command) const
            {
                std::string alias;
                if (const auto* field = OptionalField(command, "as"))
                {
                    alias = String(*field);
                    if (alias.empty() || alias == "selected" || alias.starts_with('$') || m_Aliases.contains(alias))
                        throw std::runtime_error("Expected a new alias (without a leading $, distinct from selected)");
                }
                return alias;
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
                        CheckFields(command, {"op", "target"});
                        auto instance = m_Doc.GetPrefabInstance(target);
                        if (!instance) throw std::runtime_error("Target is not a prefab instance");
                        if (op == "refresh-prefab")
                        {
                            Require(m_Doc.RefreshPrefab(target));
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
            CheckFields(parsed.GetValue(), {"version", "commands"});
            if (const auto* version = OptionalField(parsed.GetValue(), "version"))
            {
                const bool supported = (version->GetType() == JsonType::Integer && version->GetInteger() == SceneCommandVersion) ||
                    (version->IsUnsignedInteger() && version->GetUnsignedInteger() == SceneCommandVersion);
                if (!supported) throw std::runtime_error("Unsupported scene command protocol version");
            }
            if (Field(parsed.GetValue(), "commands").GetType() != JsonType::Array)
                throw std::runtime_error("commands must be an array");
            return std::move(parsed.GetValue());
        }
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
