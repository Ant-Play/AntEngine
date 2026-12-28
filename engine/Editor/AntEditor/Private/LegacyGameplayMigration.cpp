#include "LegacyGameplayMigration.h"

#include "BoxColliderComponent.h"
#include "PrefabDocument.h"
#include "RuntimePackage.h"

#include <algorithm>
#include <map>
#include <stdexcept>

namespace Ant::Editor
{
    namespace
    {
        using namespace Ant::Serialization;
        using Ant::Reflection::PropertyValue;
        using Id = Ant::Scene::SceneObjectId;

        Id BindingId(const Ant::Guid& scene, Id owner, const std::string& key)
        {
            auto hex = Ant::Game::ComputeContentSha256(
                "AntEngine/gameplay-v1/" + scene.ToString() + "/" + owner.ToString() + "/" + key);
            hex.resize(32);
            hex[12] = '8'; // Custom name-based UUID, RFC 9562 variant.
            constexpr std::string_view digits = "0123456789abcdef";
            hex[16] = digits[8 + (digits.find(hex[16]) & 3)];
            const auto text = hex.substr(0, 8) + "-" + hex.substr(8, 4) + "-" + hex.substr(12, 4) +
                              "-" + hex.substr(16, 4) + "-" + hex.substr(20);
            return Id::Parse(text).GetValue();
        }

        ScenePropertyRecord Property(std::string name, PropertyValue value)
        {
            return {std::move(name), value.GetType(), std::move(value), {}};
        }

        bool HasTranslationOnly(const SceneComponentRecord& root)
        {
            const auto transform = std::ranges::find(root.m_Properties, "RelativeTransform",
                                                      &ScenePropertyRecord::m_Name);
            if (transform == root.m_Properties.end()) return false;
            const auto matrix = transform->m_Value.AsTransform().ToMatrix();
            for (int row = 0; row < 3; ++row)
                for (int column = 0; column < 3; ++column)
                    if (matrix.At(row, column) != (row == column ? 1.0 : 0.0)) return false;
            return true;
        }
    }

    void ImportLegacyGameplayBindings(Ant::Serialization::SceneDocument& scene,
                                      const Ant::Game::LegacyGameplayBindings& legacy,
                                      const Ant::Script::ManagedComponentSchema& schema)
    {
        using namespace Ant::Serialization;
        using namespace Ant::Script;
        if (!legacy.UseSidecar(scene.m_LegacyGameplayBindingDigest, scene.m_SceneId.ToString())) return;
        legacy.CheckConflicts(scene, &schema);

        std::map<Id, SceneActorRecord*> actors;
        std::map<Id, PrefabInstance*> instances;
        for (auto& actor : scene.m_Actors) actors.emplace(actor.m_Id, &actor);
        for (auto& instance : scene.m_PrefabInstances) instances.emplace(instance.m_Actor, &instance);
        const auto owner = [&](Id id) -> SceneActorRecord& {
            auto found = actors.find(id);
            if (found == actors.end() || !found->second->m_RootComponentId.IsValid())
                throw std::runtime_error("legacy gameplay binding references a missing or rootless actor " +
                                         id.ToString() + " in scene " + scene.m_SceneId.ToString());
            return *found->second;
        };
        const auto remember = [&](Id actor, Id component) {
            if (const auto i = instances.find(actor); i != instances.end())
                i->second->m_LocalComponents.insert(component);
        };
        std::map<std::pair<Id, std::string>, std::size_t> ordinals;
        const auto nextKey = [&](Id actor, const std::string& kind) {
            return kind + "/" + std::to_string(ordinals[{actor, kind}]++);
        };
        for (const auto& old : legacy.m_Colliders)
        {
            auto& actor = owner(old.m_Actor);
            const auto root = std::ranges::find(actor.m_Components, actor.m_RootComponentId,
                                                &SceneComponentRecord::m_Id);
            if (root == actor.m_Components.end()) throw std::runtime_error("missing collider owner root");
            const auto key = nextKey(actor.m_Id, "box/" + std::to_string(static_cast<unsigned>(old.m_Kind)));
            const auto id = BindingId(scene.m_SceneId, actor.m_Id, key);
            // A legacy world-aligned box on a translation-only root is exactly local at import.
            // Previously rotated/scaled roots keep the explicit legacy convention.
            const auto space = HasTranslationOnly(*root) ? Ant::Scene::BoxColliderSpace::ComponentLocal
                                                         : Ant::Scene::BoxColliderSpace::LegacyWorldAxes;
            SceneComponentRecord box;
            box.m_Id = id;
            box.m_TypeName = "BoxColliderComponent";
            box.m_OwnerId = actor.m_Id;
            box.m_ParentId = root->m_Id;
            box.m_SiblingOrder = static_cast<std::uint64_t>(std::ranges::count(
                actor.m_Components, root->m_Id, &SceneComponentRecord::m_ParentId));
            box.m_Properties = {
                Property("Active", PropertyValue::FromBool(true)),
                Property("RelativeTransform", PropertyValue::FromTransform(Ant::Math::Transform::Identity())),
                Property("Center", PropertyValue::FromVector3(old.m_Center)),
                Property("HalfExtents", PropertyValue::FromVector3(old.m_HalfExtents)),
                Property("Kind", PropertyValue::FromInt64(static_cast<std::int64_t>(old.m_Kind))),
                Property("CoordinateSpace", PropertyValue::FromInt64(static_cast<std::int64_t>(space)))};
            actor.m_Components.push_back(std::move(box));
            scene.m_ComponentOrder.push_back(id);
            remember(actor.m_Id, id);
        }
        for (const auto& old : legacy.m_Components)
        {
            auto& actor = owner(old.m_Actor);
            const auto key = nextKey(actor.m_Id, "script/" + old.m_Type);
            const auto binding = BindingId(scene.m_SceneId, actor.m_Id, key);
            const auto* type = schema.FindClrType(old.m_Type);
            if (!type) type = schema.FindType(old.m_Type);
            auto parsed = Ant::Json::Parse(old.m_Arguments);
            if (!parsed || parsed.GetValue().GetType() != Ant::Json::ValueType::Object)
                throw std::runtime_error("invalid legacy gameplay arguments for " + old.m_Type);
            auto remaining = parsed.GetValue().GetObject();
            std::vector<std::pair<const ManagedField*, PropertyValue>> fields;
            if (type)
                for (const auto& field : type->m_Fields)
                    if (const auto found = remaining.find(field.m_Id); found != remaining.end())
                    {
                        try { fields.emplace_back(&field, ReadManagedFieldValue(field.m_Kind, found->second)); }
                        catch (const std::exception& error)
                        {
                            throw std::runtime_error("actor " + actor.m_Id.ToString() + ", " + old.m_Type + "." +
                                                     field.m_Id + ": " + error.what());
                        }
                        remaining.erase(found);
                    }
            AppendManagedComponentRecord(scene, actor, binding, type ? type->m_Id : old.m_Type,
                Ant::Json::Write(Ant::Json::Value::FromObject(std::move(remaining)), false));
            remember(actor.m_Id, binding);
            for (const auto& [field, value] : fields)
            {
                const auto id = BindingId(scene.m_SceneId, actor.m_Id, key + "/field/" + field->m_Id);
                AppendManagedFieldRecord(scene, actor, id, binding, *field, value);
                remember(actor.m_Id, id);
            }
        }
        scene.m_LegacyGameplayBindingDigest = legacy.m_SourceDigest;
    }
}
