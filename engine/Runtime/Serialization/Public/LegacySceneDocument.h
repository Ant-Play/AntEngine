#pragma once

#include "LegacySceneObjectId.h"
#include "PropertyValue.h"

#include <cstddef>
#include <string>
#include <vector>

namespace Ant::Serialization
{
    struct LegacySceneSourceLocation final
    {
        std::size_t m_Line = 0;
        std::size_t m_Column = 0;
    };

    struct LegacyScenePropertyRecord final
    {
        std::string m_Name;
        Ant::Reflection::PropertyValue m_Value;
        LegacySceneSourceLocation m_SourceLocation;
    };

    struct LegacySceneComponentRecord final
    {
        LegacySceneObjectId m_Id;
        std::string m_TypeName;
        std::vector<LegacyScenePropertyRecord> m_Properties;
        LegacySceneSourceLocation m_SourceLocation;
    };

    struct LegacySceneActorRecord final
    {
        LegacySceneObjectId m_Id;
        std::string m_TypeName = "Actor";
        std::string m_Label;
        std::vector<LegacySceneComponentRecord> m_Components;
        LegacySceneSourceLocation m_SourceLocation;
    };

    struct LegacySceneDocument final
    {
        int m_Version = 1;
        std::vector<LegacySceneActorRecord> m_Actors;
        std::string m_SourceName;
    };
}
