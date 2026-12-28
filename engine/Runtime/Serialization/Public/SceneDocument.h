#pragma once

#include "Identifiers/SceneObjectId.h"
#include "Misc/Guid.h"
#include "PropertyValue.h"
#include "PrefabInstance.h"
#include "Serialization/Json.h"
#include "SerializationDiagnostics.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace Ant::Serialization
{
    struct SceneFieldSource final
    {
        std::string m_Path;
        Ant::Json::SourceSpan m_KeySpan;
        Ant::Json::SourceSpan m_ValueSpan;
    };

    struct SceneRecordSource final
    {
        Ant::Json::SourceSpan m_RecordSpan;
        std::map<std::string, SceneFieldSource, std::less<>> m_Fields;
    };

    struct ScenePropertyRecord final
    {
        std::string m_Name;
        Ant::Reflection::PropertyValueType m_DeclaredType =
            Ant::Reflection::PropertyValueType::Unsupported;
        Ant::Reflection::PropertyValue m_Value;
        SceneRecordSource m_Source;
    };

    struct SceneComponentRecord final
    {
        Ant::Scene::SceneObjectId m_Id;
        std::string m_TypeName;
        Ant::Scene::SceneObjectId m_OwnerId;
        Ant::Scene::SceneObjectId m_ParentId;
        std::uint64_t m_SiblingOrder = 0;
        std::vector<ScenePropertyRecord> m_Properties;
        SceneRecordSource m_Source;
    };

    struct SceneActorRecord final
    {
        Ant::Scene::SceneObjectId m_Id;
        std::string m_TypeName;
        std::string m_Label;
        std::vector<ScenePropertyRecord> m_Properties;
        Ant::Scene::SceneObjectId m_RootComponentId;
        std::vector<SceneComponentRecord> m_Components;
        SceneRecordSource m_Source;
    };

    struct SceneDocument final
    {
        int m_FileVersion = 2;
        Ant::Guid m_SceneId;
        std::vector<SceneActorRecord> m_Actors;
        std::vector<Ant::Scene::SceneObjectId> m_ComponentOrder;
        std::vector<PrefabInstance> m_PrefabInstances;
        std::string m_SourceName;
        bool m_bMigratedFromLegacy = false;
        bool m_bNormalized = false;
        bool m_bRequiresV2Save = false;
        SerializationDiagnostics m_Diagnostics;
        SceneRecordSource m_Source;
        // An exact v1 sidecar binding list already incorporated into this scene.
        // Empty for newly authored scenes and old scenes awaiting migration.
        std::string m_LegacyGameplayBindingDigest;
    };
}
