#pragma once

#include "AssetReference.h"
#include "SceneDocument.h"
#include "SceneMigrationContext.h"

#include <span>

namespace Ant::Editor::SceneEdits
{
    using Ant::Scene::SceneObjectId;
    using Ant::Serialization::SceneActorRecord;
    using Ant::Serialization::SceneComponentRecord;
    using Ant::Serialization::SceneDocument;
    using Ant::Serialization::ScenePropertyRecord;
    using Ant::Serialization::SceneValidationServices;

    SceneActorRecord* FindActor(SceneDocument& document, SceneObjectId id);
    SceneComponentRecord* FindComponent(SceneDocument& document, SceneObjectId id);
    Ant::Status AddActor(SceneDocument& document, SceneValidationServices services,
                         std::string label, const Ant::Asset::AssetReference* mesh,
                         SceneObjectId& selection);
    Ant::Status AddComponent(SceneDocument& document, SceneValidationServices services,
                             SceneObjectId owner, std::string_view typeName);
    Ant::Status AppendActors(const SceneDocument& source, SceneDocument& target, std::span<const SceneObjectId> ids,
                             std::vector<SceneObjectId>& copies, bool rename);
    Ant::Status DuplicateActors(SceneDocument& document, std::span<const SceneObjectId> ids,
                                std::vector<SceneObjectId>& copies);
    Ant::Status Remove(SceneDocument& document, SceneValidationServices services, SceneObjectId id,
                       bool actor, SceneObjectId& selection);
    Ant::Status Reparent(SceneDocument& document, SceneObjectId id, SceneObjectId parent);
    Ant::Status WriteProperty(SceneDocument& document, SceneValidationServices services,
                              SceneObjectId target, std::string_view name,
                              const Ant::Reflection::PropertyValue& value, bool* changed = nullptr);
    void Fork(SceneDocument& document, SceneObjectId& selection, std::span<SceneObjectId> additional);
} // namespace Ant::Editor::SceneEdits
