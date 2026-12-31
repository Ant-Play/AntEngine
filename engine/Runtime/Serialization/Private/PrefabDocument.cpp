#include "PrefabDocument.h"
#include "TypeRegistry.h"

#include <algorithm>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace Ant::Serialization
{
    namespace
    {
        using Id = Ant::Scene::SceneObjectId;
        using AssetId = Ant::Asset::AssetId;
        using AssetType = Ant::Asset::AssetType;
        using PropertyValue = Ant::Reflection::PropertyValue;
        using PropertyType = Ant::Reflection::PropertyValueType;
        using Json = Ant::Json::Value;
        using JsonType = Ant::Json::ValueType;
        using IdMap = std::map<Id, Id>;
        using PropertyRows = std::vector<ScenePropertyRecord>;
        using TextResult = Ant::Result<std::string, std::string>;

        constexpr std::uint64_t CurrentVersion = 1;
        constexpr std::uint64_t LocalComponentsVersion = 2;

        bool ValuesEqual(const PropertyValue& a, const PropertyValue& b)
        {
            if (a.IsSemanticallyEqual(b))
                return true;
            if (a.GetType() != PropertyType::AssetReference || b.GetType() != PropertyType::AssetReference)
                return false;
            const auto left = Ant::Asset::AssetReference::Parse(a.AsAssetReference().m_Path);
            const auto right = Ant::Asset::AssetReference::Parse(b.AsAssetReference().m_Path);
            if (!left || !right)
                return false;
            const auto& x = left.GetValue();
            const auto& y = right.GetValue();
            if (x.GetTypeHint() != AssetType::Unknown && y.GetTypeHint() != AssetType::Unknown &&
                x.GetTypeHint() != y.GetTypeHint())
                return false;
            return x.GetAssetPath() == y.GetAssetPath() &&
                (!x.IsPersistent() || !y.IsPersistent() || x.GetId() == y.GetId());
        }

        const Json* Field(const Json& value, std::string_view name)
        {
            if (value.GetType() != JsonType::Object)
                return nullptr;
            const auto found = value.GetObject().find(name);
            return found == value.GetObject().end() ? nullptr : &found->second;
        }

        bool ReadUInt(const Json* value, std::uint64_t& output)
        {
            if (!value)
                return false;
            if (value->IsUnsignedInteger())
                output = value->GetUnsignedInteger();
            else if (value->GetType() == JsonType::Integer && value->GetInteger() >= 0)
                output = static_cast<std::uint64_t>(value->GetInteger());
            else
                return false;
            return true;
        }

        bool ReadId(std::string_view text, Id& output)
        {
            return Id::TryParse(text, output) && output.ToString() == text;
        }

        bool ReadId(const Json* value, Id& output)
        {
            return value && value->GetType() == JsonType::String &&
                   ReadId(value->GetString(), output);
        }

        std::string DescribeFailure(const SceneOperationFailure& error)
        {
            for (const auto& diagnostic : error.m_Diagnostics.GetRecords())
                if (diagnostic.m_Severity == SerializationDiagnosticSeverity::Error)
                    return diagnostic.m_FieldPath.empty() ? diagnostic.m_Message
                        : diagnostic.m_FieldPath + ": " + diagnostic.m_Message;
            return "scene template validation failed";
        }

        Id FreshId()
        {
            return Id::Create(Ant::Guid::NewGuid()).GetValue();
        }

        template <typename T>
        auto FindActor(T& scene, Id id)
        {
            auto found = std::ranges::find(scene.m_Actors, id, &SceneActorRecord::m_Id);
            return found == scene.m_Actors.end() ? nullptr : &*found;
        }

        template <typename T>
        auto FindProperty(T& actor, Id id, std::string_view name)
        {
            auto* rows = &actor.m_Properties;
            if (actor.m_Id != id)
            {
                auto component = std::ranges::find(actor.m_Components, id, &SceneComponentRecord::m_Id);
                if (component == actor.m_Components.end())
                    return static_cast<decltype(&rows->front())>(nullptr);
                rows = &component->m_Properties;
            }
            auto property = std::ranges::find_if(*rows, [name](const auto& row) { return row.m_Name == name; });
            return property == rows->end() ? nullptr : &*property;
        }

        IdMap FreshMapping(const SceneActorRecord& actor)
        {
            IdMap ids{{actor.m_Id, FreshId()}};
            for (const auto& component : actor.m_Components)
                ids.emplace(component.m_Id, FreshId());
            return ids;
        }

        IdMap Inverted(const IdMap& mapping)
        {
            IdMap inverse;
            for (const auto& [source, target] : mapping)
                inverse.emplace(target, source);
            return inverse;
        }

        Ant::Status RemapReference(PropertyValue& value, const IdMap& ids, std::string_view field)
        {
            if (value.GetType() != PropertyType::SceneObjectReference)
                return Ant::Status::Success();
            const auto id = value.AsSceneObjectReference().m_Id;
            if (!id.IsValid())
                return Ant::Status::Success();
            const auto mapped = ids.find(id);
            if (mapped == ids.end())
                return Ant::Status::Failure("prefab property '" + std::string(field) +
                    "' refers to object " + id.ToString() + " outside its actor hierarchy");
            value = PropertyValue::FromSceneObjectReference(mapped->second);
            return Ant::Status::Success();
        }

        Ant::Status RemapProperties(PropertyRows& properties, const IdMap& mapping)
        {
            for (auto& property : properties)
            {
                auto result = RemapReference(property.m_Value, mapping, property.m_Name);
                if (!result)
                    return result;
                property.m_Source = {};
            }
            return Ant::Status::Success();
        }

        Ant::Result<SceneActorRecord, std::string> MapActor(SceneActorRecord actor, const IdMap& ids)
        {
            using Result = Ant::Result<SceneActorRecord, std::string>;
            actor.m_Id = ids.at(actor.m_Id);
            if (actor.m_RootComponentId.IsValid())
                actor.m_RootComponentId = ids.at(actor.m_RootComponentId);
            actor.m_Source = {};
            auto checked = RemapProperties(actor.m_Properties, ids);
            if (!checked)
                return Result::Failure(checked.GetError());
            for (auto& component : actor.m_Components)
            {
                component.m_Id = ids.at(component.m_Id);
                component.m_OwnerId = actor.m_Id;
                if (component.m_ParentId.IsValid())
                    component.m_ParentId = ids.at(component.m_ParentId);
                component.m_Source = {};
                checked = RemapProperties(component.m_Properties, ids);
                if (!checked)
                    return Result::Failure(checked.GetError());
            }
            return Result::Success(std::move(actor));
        }

        bool IsTemplate(const PrefabDocument& prefab)
        {
            return prefab.m_Revision > 0 && prefab.m_Template.m_Actors.size() == 1 &&
                   prefab.m_Template.m_PrefabInstances.empty();
        }

        Ant::Status CheckInstanceAsset(const PrefabInstance& instance, const PrefabDocument& prefab)
        {
            if (!IsTemplate(prefab))
                return Ant::Status::Failure("prefab requires one actor hierarchy and a positive revision");
            const auto root = instance.m_Mapping.find(prefab.m_Template.m_Actors.front().m_Id);
            if (root == instance.m_Mapping.end() || root->second != instance.m_Actor)
                return Ant::Status::Failure("prefab template actor identity changed for instance " +
                    instance.m_Actor.ToString());
            return Ant::Status::Success();
        }

        Ant::Status MergeOverrides(
            const SceneActorRecord& prior, SceneActorRecord& replacement,
            const PrefabInstance& instance, const IdMap& mapping)
        {
            for (const auto& key : instance.m_Overrides)
            {
                auto nextId = mapping.find(key.m_TemplateObject);
                const auto oldId = instance.m_Mapping.find(key.m_TemplateObject);
                const auto* previous = oldId == instance.m_Mapping.end() ? nullptr
                    : FindProperty(prior, oldId->second, key.m_Property);
                auto* next = nextId == mapping.end() ? nullptr
                    : FindProperty(replacement, nextId->second, key.m_Property);
                if (!previous || !next || previous->m_DeclaredType != next->m_DeclaredType)
                    return Ant::Status::Failure("prefab revision removed or changed override '" +
                        key.m_Property + "' on template object " + key.m_TemplateObject.ToString());
                next->m_Value = previous->m_Value;
            }
            return Ant::Status::Success();
        }

        Ant::Status ParseInstance(const Json& item, PrefabInstance& instance, bool& migrated)
        {
            const auto* asset = Field(item, "Asset");
            const auto* map = Field(item, "Mapping");
            const auto* overrides = Field(item, "Overrides");
            const auto* local = Field(item, "LocalComponents");
            std::uint64_t version = 0;
            if (!ReadUInt(Field(item, "FileVersion"), version) || version > LocalComponentsVersion)
                return Ant::Status::Failure("unsupported prefab instance FileVersion");
            const bool legacy = version == 0;
            if (!asset || asset->GetType() != JsonType::String ||
                !ReadUInt(Field(item, "Revision"), instance.m_Revision) ||
                !ReadId(Field(item, "Actor"), instance.m_Actor) || !map ||
                map->GetType() != JsonType::Object ||
                (!legacy && !overrides) || (overrides && overrides->GetType() != JsonType::Array) ||
                (version == LocalComponentsVersion) != (local != nullptr) ||
                (local && local->GetType() != JsonType::Array) ||
                item.GetObject().size() != (overrides ? 6u : 5u) + (local ? 1u : 0u))
                return Ant::Status::Failure("invalid prefab instance fields");
            auto reference = Ant::Asset::AssetReference::Parse(asset->GetString());
            if (!reference || !reference.GetValue().IsPersistent() ||
                reference.GetValue().GetTypeHint() != AssetType::Prefab)
                return Ant::Status::Failure("Asset must be a persistent Prefab reference");
            instance.m_Asset = std::move(reference.GetValue());
            for (const auto& [templateKey, sceneId] : map->GetObject())
            {
                Id from;
                Id to;
                if (!ReadId(templateKey, from) || !ReadId(&sceneId, to))
                    return Ant::Status::Failure("Mapping contains an invalid object ID");
                instance.m_Mapping.emplace(from, to);
            }
            if (overrides)
            {
                for (const auto& entry : overrides->GetArray())
                {
                    PrefabOverride key;
                    const auto* property = Field(entry, "Property");
                    if (!ReadId(Field(entry, "Object"), key.m_TemplateObject) || !property ||
                        property->GetType() != JsonType::String || entry.GetObject().size() != 2)
                        return Ant::Status::Failure("invalid prefab override fields");
                    key.m_Property = property->GetString();
                    if (!instance.m_Overrides.insert(std::move(key)).second)
                        return Ant::Status::Failure("duplicate prefab property override");
                }
            }
            if (local)
                for (const auto& entry : local->GetArray())
                {
                    Id id;
                    if (!ReadId(&entry, id) || !instance.m_LocalComponents.insert(id).second)
                        return Ant::Status::Failure("LocalComponents contains an invalid or repeated object ID");
                }
            migrated |= legacy;
            return Ant::Status::Success();
        }
    }

    PrefabResult ParsePrefabDocument(std::string_view bytes, SceneValidationServices services,
                                     std::string sourceName)
    {
        if (bytes.starts_with("\xEF\xBB\xBF"))
            bytes.remove_prefix(3);
        auto fail = [&](std::string reason) {
            return PrefabResult::Failure(sourceName.empty() ? std::move(reason) :
                sourceName + ": " + reason);
        };
        auto parsed = Ant::Json::Parse(bytes, sourceName);
        if (!parsed)
        {
            const auto& error = parsed.GetError();
            return fail("line " + std::to_string(error.m_Line) + ", column " +
                std::to_string(error.m_Column) + ": " + error.m_Message);
        }
        const auto& root = parsed.GetValue();
        const auto* format = Field(root, "Format");
        const auto* document = Field(root, "Template");
        std::uint64_t version = 0;
        if (!format || format->GetType() != JsonType::String || format->GetString() != "AntPrefab")
            return fail("Format must be AntPrefab");
        if (!ReadUInt(Field(root, "FileVersion"), version) || version > CurrentVersion)
            return fail("unsupported prefab FileVersion");
        PrefabDocument prefab;
        if (!document || root.GetObject().size() != (version ? 4 : 3) ||
            (version && !ReadUInt(Field(root, "Revision"), prefab.m_Revision)))
            return fail("invalid prefab document fields");
        auto text = Ant::Json::TryWrite(*document, false);
        if (!text)
            return fail(text.GetError().m_Message);
        auto validated = ParseMigrateValidateSceneDocument(
            std::as_bytes(std::span(text.GetValue())), services, nullptr, sourceName + "#Template");
        if (!validated)
            return fail(DescribeFailure(validated.GetError()));
        prefab.m_Template = validated.GetValue().GetDocument();
        if (!IsTemplate(prefab))
            return fail("Template must contain one actor hierarchy with no nested instances and a positive Revision");
        return PrefabResult::Success(std::move(prefab));
    }

    TextResult WritePrefabDocument(const PrefabDocument& prefab, SceneValidationServices services)
    {
        if (!IsTemplate(prefab))
            return TextResult::Failure("invalid prefab template");
        auto validated = ValidateSceneDocument(SceneDocument(prefab.m_Template), services);
        if (!validated)
            return TextResult::Failure(DescribeFailure(validated.GetError()));
        auto scene = WriteSceneDocument(validated.GetValue());
        if (!scene)
            return TextResult::Failure(DescribeFailure(scene.GetError()));
        auto root = Ant::Json::Parse(scene.GetValue());
        if (!root)
            return TextResult::Failure(root.GetError().m_Message);
        auto encoded = Ant::Json::TryWrite(Json::FromObject({
            {"Format", Json::FromString("AntPrefab")},
            {"FileVersion", Json::FromUInt64(CurrentVersion)},
            {"Revision", Json::FromUInt64(prefab.m_Revision)},
            {"Template", std::move(root.GetValue())},
        }), true);
        if (!encoded)
            return TextResult::Failure(encoded.GetError().m_Message);
        encoded.GetValue().push_back('\n');
        return TextResult::Success(std::move(encoded.GetValue()));
    }

    PrefabResult MakePrefabDocument(const SceneDocument& scene, Id id)
    {
        const auto* actor = FindActor(scene, id);
        if (!actor)
            return PrefabResult::Failure("select an actor to create a prefab");
        const auto mapping = FreshMapping(*actor);
        auto copy = MapActor(*actor, mapping);
        if (!copy)
            return PrefabResult::Failure(copy.GetError());
        PrefabDocument prefab;
        prefab.m_Template.m_SceneId = Ant::Guid::NewGuid();
        prefab.m_Template.m_Actors.push_back(std::move(copy.GetValue()));
        for (const Id component : scene.m_ComponentOrder)
            if (const auto mapped = mapping.find(component); mapped != mapping.end())
                prefab.m_Template.m_ComponentOrder.push_back(mapped->second);
        return PrefabResult::Success(std::move(prefab));
    }

    Ant::Result<SceneDocument, std::string> ExpandRuntimePrefab(
        const PrefabDocument& prefab, std::map<Id, Id>& mapping)
    {
        using Result = Ant::Result<SceneDocument, std::string>;
        if (!IsTemplate(prefab))
            return Result::Failure("invalid prefab template");
        const auto& actor = prefab.m_Template.m_Actors.front();
        IdMap reconciled;
        const auto claim = [&](Id source) {
            const auto found = mapping.find(source);
            reconciled.emplace(source, found == mapping.end() ? FreshId() : found->second);
        };
        claim(actor.m_Id);
        for (const auto& component : actor.m_Components)
            claim(component.m_Id);
        auto expanded = MapActor(actor, reconciled);
        if (!expanded)
            return Result::Failure(expanded.GetError());
        SceneDocument scene;
        scene.m_SceneId = prefab.m_Template.m_SceneId;
        scene.m_Actors.push_back(std::move(expanded.GetValue()));
        for (const auto id : prefab.m_Template.m_ComponentOrder)
            scene.m_ComponentOrder.push_back(reconciled.at(id));
        mapping = std::move(reconciled);
        return Result::Success(std::move(scene));
    }

    Id FindTemplateObject(const PrefabInstance& instance, Id object)
    {
        const auto found = std::ranges::find_if(instance.m_Mapping,
            [object](const auto& entry) { return entry.second == object; });
        return found == instance.m_Mapping.end() ? Id{} : found->first;
    }

    const PrefabInstance* FindPrefabInstance(const SceneDocument& scene, Id object)
    {
        auto found = std::ranges::find_if(scene.m_PrefabInstances,
            [object](const auto& instance) { return FindTemplateObject(instance, object).IsValid(); });
        return found == scene.m_PrefabInstances.end() ? nullptr : &*found;
    }

    PrefabInstance* FindPrefabInstance(SceneDocument& scene, Id object)
    {
        return const_cast<PrefabInstance*>(FindPrefabInstance(std::as_const(scene), object));
    }

    Ant::Result<Id, std::string> PlacePrefab(
        SceneDocument& scene, const PrefabDocument& prefab, Ant::Asset::AssetReference asset)
    {
        using Result = Ant::Result<Id, std::string>;
        if (!IsTemplate(prefab))
            return Result::Failure("invalid prefab template");
        const auto& base = prefab.m_Template.m_Actors.front();
        PrefabInstance instance;
        instance.m_Asset = std::move(asset);
        instance.m_Revision = prefab.m_Revision;
        instance.m_Mapping = FreshMapping(base);
        auto placed = MapActor(base, instance.m_Mapping);
        if (!placed)
            return Result::Failure(placed.GetError());
        instance.m_Actor = placed.GetValue().m_Id;
        const Id id = instance.m_Actor;
        for (const Id component : prefab.m_Template.m_ComponentOrder)
            scene.m_ComponentOrder.push_back(instance.m_Mapping.at(component));
        scene.m_Actors.push_back(std::move(placed.GetValue()));
        scene.m_PrefabInstances.push_back(std::move(instance));
        return Result::Success(id);
    }

    Ant::Status ValidatePrefabMapping(
        const SceneDocument& scene, const PrefabInstance& instance, const PrefabDocument& prefab,
        bool checkValues)
    {
        const auto* placed = FindActor(scene, instance.m_Actor);
        if (!placed)
            return Ant::Status::Failure("expanded prefab actor was not found: " + instance.m_Actor.ToString());
        return ValidatePrefabMapping(*placed, instance, prefab, checkValues);
    }

    Ant::Status ValidatePrefabMapping(
        const SceneActorRecord& placed, const PrefabInstance& instance, const PrefabDocument& prefab,
        bool checkValues, std::span<const PrefabPendingValue> pending)
    {
        return ValidateStagedPrefabMapping(placed,instance,prefab,checkValues,pending,instance.m_Overrides);
    }

    Ant::Status ValidateStagedPrefabMapping(
        const SceneActorRecord& placed, const PrefabInstance& instance, const PrefabDocument& prefab,
        bool checkValues, std::span<const PrefabPendingValue> pending, const std::set<PrefabOverride>& overrides)
    {
        auto checked = CheckInstanceAsset(instance, prefab);
        if (!checked)
            return checked;
        if (instance.m_Revision != prefab.m_Revision)
            return Ant::Status::Success();
        const auto& base = prefab.m_Template.m_Actors.front();
        if (placed.m_Id != instance.m_Actor || placed.m_TypeName != base.m_TypeName || placed.m_Label != base.m_Label ||
            instance.m_Mapping.size() != base.m_Components.size() + 1)
            return Ant::Status::Failure("stale prefab object mapping for actor " + instance.m_Actor.ToString());

        auto matchesMapping = [&](Id templateId, Id actualId) {
            if (!templateId.IsValid())
                return !actualId.IsValid();
            const auto mapped = instance.m_Mapping.find(templateId);
            return mapped != instance.m_Mapping.end() && mapped->second == actualId;
        };
        if (!matchesMapping(base.m_RootComponentId, placed.m_RootComponentId))
            return Ant::Status::Failure("prefab instance root differs from its template");

        auto verifyDefaults = [&](Id templateId, Id target, const PropertyRows& expected,
                                  const PropertyRows& actualRows) -> Ant::Status {
            for (const auto& value : expected)
            {
                // A single transform override is common. Avoid allocating a key for every default field.
                const bool overridden = overrides.size() <= 4
                    ? std::ranges::any_of(overrides, [&](const PrefabOverride& key) {
                        return key.m_TemplateObject == templateId && key.m_Property == value.m_Name;
                    })
                    : overrides.contains({templateId, value.m_Name});
                if (overridden)
                    continue;
                const auto actual = std::ranges::find(actualRows, value.m_Name, &ScenePropertyRecord::m_Name);
                if (actual == actualRows.end() || actual->m_DeclaredType != value.m_DeclaredType)
                    return Ant::Status::Failure("prefab property is missing or has a different type: " +
                        target.ToString() + "." + value.m_Name);
                const PropertyValue* effective = &actual->m_Value;
                if (!pending.empty())
                {
                    const auto item = std::ranges::find(pending, effective, &PrefabPendingValue::m_Field);
                    if (item != pending.end())
                    {
                        if (!item->m_Replacement || item->m_Replacement->GetType() != value.m_DeclaredType)
                            return Ant::Status::Failure("prefab pending value has a different type: " + value.m_Name);
                        effective = item->m_Replacement;
                    }
                }
                const bool same = value.m_DeclaredType == PropertyType::SceneObjectReference
                    ? matchesMapping(value.m_Value.AsSceneObjectReference().m_Id, effective->AsSceneObjectReference().m_Id)
                    : ValuesEqual(value.m_Value, *effective);
                if (!same)
                    return Ant::Status::Failure("expanded prefab property differs without an override: " +
                        target.ToString() + "." + value.m_Name);
            }
            return Ant::Status::Success();
        };
        for (const auto& component : base.m_Components)
        {
            const auto id = instance.m_Mapping.find(component.m_Id);
            if (id == instance.m_Mapping.end())
                return Ant::Status::Failure("missing prefab component mapping for " + component.m_Id.ToString());
            const auto actual = std::ranges::find(placed.m_Components, id->second, &SceneComponentRecord::m_Id);
            if (actual == placed.m_Components.end() || actual->m_TypeName != component.m_TypeName)
                return Ant::Status::Failure("stale prefab component mapping for " + component.m_Id.ToString());
            if (!matchesMapping(component.m_ParentId, actual->m_ParentId) ||
                actual->m_SiblingOrder != component.m_SiblingOrder)
                return Ant::Status::Failure("prefab instance attachment differs from template object " +
                    component.m_Id.ToString());
            if (checkValues)
            {
                auto values = verifyDefaults(component.m_Id, actual->m_Id, component.m_Properties, actual->m_Properties);
                if (!values)
                    return values;
            }
        }
        return checkValues ? verifyDefaults(base.m_Id, placed.m_Id, base.m_Properties, placed.m_Properties) :
            Ant::Status::Success();
    }

    namespace
    {
        struct PrefabRefresh final
        {
            SceneActorRecord* m_Previous = nullptr;
            PrefabInstance* m_Instance = nullptr;
            SceneActorRecord m_Replacement;
            IdMap m_Mapping;
            std::vector<Id> m_ReplacementComponentOrder;
            bool m_bOrderChanged = false;
        };

        using RefreshResult = Ant::Result<PrefabRefresh, std::string>;

        RefreshResult PreparePrefabRefresh(
            SceneActorRecord& prior, PrefabInstance& instance, const PrefabDocument& prefab)
        {
            auto checked = ValidatePrefabMapping(prior, instance, prefab, false);
            if (!checked)
                return RefreshResult::Failure(checked.GetError());
            const auto& base = prefab.m_Template.m_Actors.front();
            if (prior.m_TypeName != base.m_TypeName)
                return RefreshResult::Failure("prefab revision changed the actor type");
            IdMap mapping{{base.m_Id, prior.m_Id}};
            for (const auto& component : base.m_Components)
            {
                const auto old = instance.m_Mapping.find(component.m_Id);
                if (old == instance.m_Mapping.end())
                    mapping.emplace(component.m_Id, FreshId());
                else
                {
                    const auto placed = std::ranges::find(prior.m_Components, old->second, &SceneComponentRecord::m_Id);
                    if (placed == prior.m_Components.end() || placed->m_TypeName != component.m_TypeName)
                        return RefreshResult::Failure("prefab revision changed the type of " + component.m_Id.ToString());
                    mapping.emplace(component.m_Id, old->second);
                }
            }
            auto replacement = MapActor(base, mapping);
            if (!replacement)
                return RefreshResult::Failure(replacement.GetError());
            checked = MergeOverrides(prior, replacement.GetValue(), instance, mapping);
            if (!checked)
                return RefreshResult::Failure(checked.GetError());

            std::vector<Id> order;
            order.reserve(prefab.m_Template.m_ComponentOrder.size() + instance.m_LocalComponents.size());
            for (const Id id : prefab.m_Template.m_ComponentOrder)
                order.push_back(mapping.at(id));
            std::unordered_map<Id, std::vector<std::size_t>> localSiblings;
            std::unordered_map<Id, std::uint64_t> templateChildCount;
            std::unordered_set<Id> surviving;
            for (const auto& component : replacement.GetValue().m_Components)
            {
                surviving.insert(component.m_Id);
                if (component.m_ParentId.IsValid())
                    ++templateChildCount[component.m_ParentId];
            }
            auto& parts = replacement.GetValue().m_Components;
            for (const auto& component : prior.m_Components)
                if (instance.m_LocalComponents.contains(component.m_Id))
                {
                    if (component.m_ParentId.IsValid())
                    {
                        if (!surviving.contains(component.m_ParentId) &&
                            !instance.m_LocalComponents.contains(component.m_ParentId))
                            return RefreshResult::Failure("prefab revision removed parent of local component " +
                                                          component.m_Id.ToString());
                        localSiblings[component.m_ParentId].push_back(parts.size());
                    }
                    parts.push_back(component);
                    order.push_back(component.m_Id);
                }
            for (auto& [parent, children] : localSiblings)
            {
                std::ranges::sort(children, {}, [&](std::size_t index) { return parts[index].m_SiblingOrder; });
                auto next = templateChildCount[parent];
                for (const auto child : children)
                    parts[child].m_SiblingOrder = next++;
            }
            const bool orderChanged = !std::ranges::equal(prior.m_Components, order,
                std::ranges::equal_to{}, &SceneComponentRecord::m_Id);
            return RefreshResult::Success({
                &prior, &instance, std::move(replacement.GetValue()), std::move(mapping),
                std::move(order), orderChanged});
        }

        void CommitPrefabRefreshes(SceneDocument& scene, std::span<PrefabRefresh> changes, std::uint64_t revision)
        {
            std::unordered_map<Id, std::size_t> changedComponents;
            std::size_t removed = 0;
            std::size_t inserted = 0;
            for (std::size_t index = 0; index < changes.size(); ++index)
            {
                const auto& change = changes[index];
                if (!change.m_bOrderChanged)
                    continue;
                for (const auto& component : change.m_Previous->m_Components)
                    changedComponents.emplace(component.m_Id, index);
                removed += change.m_Previous->m_Components.size();
                inserted += change.m_ReplacementComponentOrder.size();
            }
            if (removed != 0 || inserted != 0)
            {
                std::vector<Id> order;
                order.reserve(scene.m_ComponentOrder.size() - removed + inserted);
                std::vector<bool> emitted(changes.size());
                const auto append = [&](std::size_t index) {
                    const auto& ids = changes[index].m_ReplacementComponentOrder;
                    order.insert(order.end(), ids.begin(), ids.end());
                    emitted[index] = true;
                };
                for (const Id id : scene.m_ComponentOrder)
                {
                    const auto found = changedComponents.find(id);
                    if (found == changedComponents.end())
                        order.push_back(id);
                    else if (!emitted[found->second])
                        append(found->second);
                }
                for (std::size_t index = 0; index < changes.size(); ++index)
                    if (changes[index].m_bOrderChanged && !emitted[index])
                        append(index);
                scene.m_ComponentOrder = std::move(order);
            }
            for (auto& change : changes)
            {
                *change.m_Previous = std::move(change.m_Replacement);
                change.m_Instance->m_Mapping = std::move(change.m_Mapping);
                change.m_Instance->m_Revision = revision;
            }
        }
    }

    Ant::Status RefreshPrefab(SceneDocument& scene, PrefabInstance& instance, const PrefabDocument& prefab)
    {
        auto* prior = FindActor(scene, instance.m_Actor);
        if (!prior)
            return Ant::Status::Failure("expanded prefab actor was not found: " + instance.m_Actor.ToString());
        auto change = PreparePrefabRefresh(*prior, instance, prefab);
        if (!change)
            return Ant::Status::Failure(change.GetError());
        CommitPrefabRefreshes(scene, std::span{&change.GetValue(), 1}, prefab.m_Revision);
        return Ant::Status::Success();
    }

    Ant::Status RefreshPrefabInstances(
        SceneDocument& scene, const AssetId& asset, const PrefabDocument& prefab)
    {
        std::unordered_map<Id, SceneActorRecord*> actors;
        actors.reserve(scene.m_Actors.size());
        for (auto& actor : scene.m_Actors)
            actors.emplace(actor.m_Id, &actor);
        std::vector<PrefabRefresh> changes;
        for (auto& instance : scene.m_PrefabInstances)
        {
            if (instance.m_Asset.GetId() != asset)
                continue;
            const auto actor = actors.find(instance.m_Actor);
            if (actor == actors.end())
                return Ant::Status::Failure("expanded prefab actor was not found: " + instance.m_Actor.ToString());
            auto change = PreparePrefabRefresh(*actor->second, instance, prefab);
            if (!change)
                return Ant::Status::Failure(change.GetError());
            changes.push_back(std::move(change.GetValue()));
        }
        CommitPrefabRefreshes(scene, changes, prefab.m_Revision);
        return Ant::Status::Success();
    }

    Ant::Status ReconcilePrefabOverride(
        SceneDocument& scene, PrefabInstance& instance, const PrefabDocument& prefab,
        Id sceneObject, std::string_view name)
    {
        auto* actor = FindActor(scene, instance.m_Actor);
        if (!actor)
            return Ant::Status::Failure("expanded prefab actor was not found: " + instance.m_Actor.ToString());
        return ReconcilePrefabOverride(*actor, instance, prefab, sceneObject, name);
    }

    Ant::Status ReconcilePrefabOverride(
        SceneActorRecord& actor, PrefabInstance& instance, const PrefabDocument& prefab,
        Id sceneObject, std::string_view name)
    {
        auto* property = FindProperty(actor, sceneObject, name);
        if (!property) return Ant::Status::Failure("prefab property target is missing");
        return ReconcilePrefabValue(actor, instance, prefab, sceneObject, name, property->m_Value);
    }

    Ant::Status ReconcilePrefabValue(
        const SceneActorRecord& actor, PrefabInstance& instance, const PrefabDocument& prefab,
        Id sceneObject, std::string_view name, PropertyValue& value)
    {
        return StagePrefabValue(actor,instance,prefab,sceneObject,name,value,instance.m_Overrides);
    }

    Ant::Status StagePrefabValue(
        const SceneActorRecord& actor, const PrefabInstance& instance, const PrefabDocument& prefab,
        Id sceneObject, std::string_view name, PropertyValue& value, std::set<PrefabOverride>& candidate)
    {
        const Id templateObject = FindTemplateObject(instance, sceneObject);
        const auto* property = FindProperty(actor, sceneObject, name);
        if (actor.m_Id != instance.m_Actor || !property || !templateObject.IsValid() ||
            property->m_DeclaredType != value.GetType())
            return Ant::Status::Failure("prefab property target is missing or has an incompatible type");
        auto checked = CheckInstanceAsset(instance, prefab);
        if (!checked)
            return checked;
        PrefabOverride key{templateObject, std::string(name)};
        if (instance.m_Revision == prefab.m_Revision)
        {
            const auto* baseline = FindProperty(prefab.m_Template.m_Actors.front(), templateObject, name);
            if (!baseline || baseline->m_DeclaredType != property->m_DeclaredType)
                return Ant::Status::Failure("property is missing from the prefab template");
            auto mapped = baseline->m_Value;
            auto remapped = RemapReference(mapped, instance.m_Mapping, name);
            if (!remapped)
                return remapped;
            if (ValuesEqual(mapped, value))
            {
                value = std::move(mapped);
                candidate.erase(key);
                return Ant::Status::Success();
            }
        }
        candidate.insert(std::move(key));
        return Ant::Status::Success();
    }

    Ant::Status PromotePrefabOverride(
        const SceneDocument& scene, const PrefabInstance& instance, PrefabDocument& prefab,
        const PrefabOverride& key)
    {
        const auto checked = CheckInstanceAsset(instance, prefab);
        if (!checked)
            return checked;
        if (!instance.m_Overrides.contains(key))
            return Ant::Status::Failure("selected property has no prefab override");
        const auto mapped = instance.m_Mapping.find(key.m_TemplateObject);
        const auto* actor = FindActor(scene, instance.m_Actor);
        const auto* overrideValue = actor && mapped != instance.m_Mapping.end()
            ? FindProperty(*actor, mapped->second, key.m_Property) : nullptr;
        auto* base = FindProperty(prefab.m_Template.m_Actors.front(), key.m_TemplateObject, key.m_Property);
        if (!overrideValue || !base || overrideValue->m_DeclaredType != base->m_DeclaredType)
            return Ant::Status::Failure("selected override is missing from the current prefab template");
        auto value = overrideValue->m_Value;
        const auto remapped = RemapReference(value, Inverted(instance.m_Mapping), key.m_Property);
        if (!remapped)
            return remapped;
        if (prefab.m_Revision == std::numeric_limits<std::uint64_t>::max())
            return Ant::Status::Failure("prefab revision limit reached");
        base->m_Value = std::move(value);
        ++prefab.m_Revision;
        return Ant::Status::Success();
    }

    Ant::Status ValidatePrefabInstances(const SceneDocument& scene, SceneValidationServices services)
    {
        if (scene.m_PrefabInstances.empty())
            return Ant::Status::Success();
        std::unordered_set<Id> seenActors;
        seenActors.reserve(scene.m_PrefabInstances.size());
        std::unordered_map<Id, const SceneActorRecord*> actors;
        actors.reserve(scene.m_Actors.size());
        std::unordered_set<Id> allObjects;
        allObjects.reserve(scene.m_Actors.size() + scene.m_ComponentOrder.size());
        for (const auto& actor : scene.m_Actors)
        {
            actors.emplace(actor.m_Id, &actor);
            allObjects.insert(actor.m_Id);
            for (const auto& component : actor.m_Components)
                allObjects.insert(component.m_Id);
        }
        for (const auto& instance : scene.m_PrefabInstances)
        {
            const auto found = actors.find(instance.m_Actor);
            if (found == actors.end() || !seenActors.insert(instance.m_Actor).second || instance.m_Revision == 0 ||
                !instance.m_Asset.IsPersistent() || instance.m_Asset.GetTypeHint() != AssetType::Prefab)
                return Ant::Status::Failure("invalid prefab asset, revision or expanded actor " + instance.m_Actor.ToString());
            const auto* actor = found->second;
            std::set<Id> expected{actor->m_Id};
            for (const auto& component : actor->m_Components)
                expected.insert(component.m_Id);
            for (const auto& [from, to] : instance.m_Mapping)
                if (!from.IsValid() || allObjects.contains(from) || expected.erase(to) != 1)
                    return Ant::Status::Failure("invalid prefab Mapping for actor " + instance.m_Actor.ToString());
            if (expected.contains(actor->m_Id) ||
                (actor->m_RootComponentId.IsValid() && expected.contains(actor->m_RootComponentId)))
                return Ant::Status::Failure("incomplete prefab Mapping for actor or root " + instance.m_Actor.ToString());
            for (const Id id : instance.m_LocalComponents)
            {
                const auto part = std::ranges::find(actor->m_Components, id, &SceneComponentRecord::m_Id);
                if (part == actor->m_Components.end() || expected.erase(id) != 1)
                    return Ant::Status::Failure("invalid local prefab component " + id.ToString());
            }
            if (!expected.empty())
                return Ant::Status::Failure("incomplete prefab Mapping for actor " + instance.m_Actor.ToString());
            for (const auto& part : actor->m_Components)
                if (instance.m_LocalComponents.contains(part.m_ParentId) &&
                    !instance.m_LocalComponents.contains(part.m_Id))
                    return Ant::Status::Failure("a template component cannot attach to a local prefab component");
            for (const auto& key : instance.m_Overrides)
            {
                const auto mapped = instance.m_Mapping.find(key.m_TemplateObject);
                if (mapped == instance.m_Mapping.end() || !FindProperty(*actor, mapped->second, key.m_Property))
                    return Ant::Status::Failure("invalid prefab override '" + key.m_Property +
                        "' on " + key.m_TemplateObject.ToString());
                const auto component = std::ranges::find(actor->m_Components, mapped->second, &SceneComponentRecord::m_Id);
                const auto& typeName = component == actor->m_Components.end() ? actor->m_TypeName : component->m_TypeName;
                const auto* type = services.m_TypeRegistry->FindType(typeName);
                const auto* info = type ? type->FindPropertyRecursive(*services.m_TypeRegistry, key.m_Property) : nullptr;
                if (!info || !info->HasFlag(Ant::Reflection::PropertyFlags::Editable))
                    return Ant::Status::Failure("prefab override names a read-only property '" + key.m_Property +
                        "' on " + key.m_TemplateObject.ToString());
            }
        }
        return Ant::Status::Success();
    }

    Ant::Status ParsePrefabInstances(const Json& json, SceneDocument& scene)
    {
        if (json.GetType() != JsonType::Array)
            return Ant::Status::Failure("PrefabInstances must be an array");
        bool migrated = false;
        for (const auto& value : json.GetArray())
        {
            PrefabInstance instance;
            auto result = ParseInstance(value, instance, migrated);
            if (!result)
                return Ant::Status::Failure("PrefabInstances[" + std::to_string(scene.m_PrefabInstances.size()) +
                    "]: " + result.GetError());
            scene.m_PrefabInstances.push_back(std::move(instance));
        }
        scene.m_bNormalized |= migrated;
        scene.m_bRequiresV2Save |= migrated;
        return Ant::Status::Success();
    }

    Json WritePrefabInstances(const SceneDocument& scene)
    {
        Json::Array entries;
        for (const auto& instance : scene.m_PrefabInstances)
        {
            Json::Object mapping;
            for (const auto& [from, to] : instance.m_Mapping)
                mapping.emplace(from.ToString(), Json::FromString(to.ToString()));
            Json::Array overrides;
            for (const auto& key : instance.m_Overrides)
                overrides.push_back(Json::FromObject({
                    {"Object", Json::FromString(key.m_TemplateObject.ToString())},
                    {"Property", Json::FromString(key.m_Property)},
                }));
            Json::Object row{
                {"Actor", Json::FromString(instance.m_Actor.ToString())},
                {"Asset", Json::FromString(instance.m_Asset.ToSerializedString())},
                {"FileVersion", Json::FromUInt64(instance.m_LocalComponents.empty() ? CurrentVersion : LocalComponentsVersion)},
                {"Mapping", Json::FromObject(std::move(mapping))},
                {"Overrides", Json::FromArray(std::move(overrides))},
                {"Revision", Json::FromUInt64(instance.m_Revision)},
            };
            if (!instance.m_LocalComponents.empty())
            {
                Json::Array local;
                for (const Id id : instance.m_LocalComponents)
                    local.push_back(Json::FromString(id.ToString()));
                row.emplace("LocalComponents", Json::FromArray(std::move(local)));
            }
            entries.push_back(Json::FromObject(std::move(row)));
        }
        return Json::FromArray(std::move(entries));
    }
}
