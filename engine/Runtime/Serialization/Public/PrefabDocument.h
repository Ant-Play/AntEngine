#pragma once

#include "SceneSerializer.h"

#include <span>

namespace Ant::Serialization
{
    struct PrefabDocument final
    {
        // The .antprefab envelope owns its schema version. The nested Scene v2 SceneId
        // supplies the embedded asset identity while its object IDs describe the template.
        std::uint64_t m_Revision = 1;
        SceneDocument m_Template;
    };

    using PrefabResult = Ant::Result<PrefabDocument, std::string>;

    [[nodiscard]] PrefabResult ParsePrefabDocument(
        std::string_view bytes, SceneValidationServices services, std::string sourceName = {});
    [[nodiscard]] Ant::Result<std::string, std::string> WritePrefabDocument(
        const PrefabDocument& prefab, SceneValidationServices services);
    [[nodiscard]] PrefabResult MakePrefabDocument(
        const SceneDocument& scene, Ant::Scene::SceneObjectId actor);
    // Expand one runtime actor using existing instance IDs where the template objects survive.
    [[nodiscard]] Ant::Result<SceneDocument, std::string> ExpandRuntimePrefab(
        const PrefabDocument& prefab,
        std::map<Ant::Scene::SceneObjectId, Ant::Scene::SceneObjectId>& mapping);

    [[nodiscard]] const PrefabInstance* FindPrefabInstance(
        const SceneDocument& scene, Ant::Scene::SceneObjectId sceneObject);
    [[nodiscard]] PrefabInstance* FindPrefabInstance(
        SceneDocument& scene, Ant::Scene::SceneObjectId sceneObject);
    [[nodiscard]] Ant::Result<Ant::Scene::SceneObjectId, std::string> PlacePrefab(
        SceneDocument& scene, const PrefabDocument& prefab, Ant::Asset::AssetReference asset);
    [[nodiscard]] Ant::Status RefreshPrefab(
        SceneDocument& scene, PrefabInstance& instance, const PrefabDocument& prefab);
    [[nodiscard]] Ant::Status RefreshPrefabInstances(
        SceneDocument& scene, const Ant::Asset::AssetId& asset, const PrefabDocument& prefab);
    [[nodiscard]] Ant::Status ReconcilePrefabOverride(
        SceneDocument& scene, PrefabInstance& instance, const PrefabDocument& prefab,
        Ant::Scene::SceneObjectId sceneObject, std::string_view property);
    [[nodiscard]] Ant::Status ReconcilePrefabOverride(
        SceneActorRecord& actor, PrefabInstance& instance, const PrefabDocument& prefab,
        Ant::Scene::SceneObjectId sceneObject, std::string_view property);
    // A batch validates its prospective values without copying or changing the live actor.
    // Both values must remain alive for the duration of ValidatePrefabMapping.
    struct PrefabPendingValue
    {
        const Ant::Reflection::PropertyValue* m_Field;
        const Ant::Reflection::PropertyValue* m_Replacement;
    };
    [[nodiscard]] Ant::Status ReconcilePrefabValue(
        const SceneActorRecord& actor, PrefabInstance& instance, const PrefabDocument& prefab,
        Ant::Scene::SceneObjectId sceneObject, std::string_view property, Ant::Reflection::PropertyValue& value);
    // Batch staging borrows immutable identity and mapping data from the live
    // instance. Only the override set and pending property values are private.
    [[nodiscard]] Ant::Status StagePrefabValue(
        const SceneActorRecord& actor, const PrefabInstance& instance, const PrefabDocument& prefab,
        Ant::Scene::SceneObjectId sceneObject, std::string_view property, Ant::Reflection::PropertyValue& value,
        std::set<PrefabOverride>& candidate);
    [[nodiscard]] Ant::Status ValidateStagedPrefabMapping(
        const SceneActorRecord& actor, const PrefabInstance& instance, const PrefabDocument& prefab,
        bool checkValues, std::span<const PrefabPendingValue> pending, const std::set<PrefabOverride>& overrides);
    [[nodiscard]] Ant::Status PromotePrefabOverride(
        const SceneDocument& scene, const PrefabInstance& instance, PrefabDocument& prefab,
        const PrefabOverride& key);

    [[nodiscard]] Ant::Status ValidatePrefabMapping(
        const SceneDocument& scene, const PrefabInstance& instance, const PrefabDocument& prefab,
        bool checkValues = true);
    [[nodiscard]] Ant::Status ValidatePrefabMapping(
        const SceneActorRecord& actor, const PrefabInstance& instance, const PrefabDocument& prefab,
        bool checkValues = true, std::span<const PrefabPendingValue> pending = {});
    [[nodiscard]] Ant::Scene::SceneObjectId FindTemplateObject(
        const PrefabInstance& instance, Ant::Scene::SceneObjectId sceneObject);
    [[nodiscard]] Ant::Status ValidatePrefabInstances(
        const SceneDocument& scene, SceneValidationServices services);
    [[nodiscard]] Ant::Status ParsePrefabInstances(
        const Ant::Json::Value& json, SceneDocument& scene);
    [[nodiscard]] Ant::Json::Value WritePrefabInstances(const SceneDocument& scene);
}
