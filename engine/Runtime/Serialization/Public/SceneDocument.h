#pragma once

#include "PropertyValue.h"
#include "SceneObjectId.h"

#include <cstddef>
#include <string>
#include <vector>

namespace Ant::Serialization
{
    struct SceneSourceLocation
    {
        std::size_t m_Line = 0;
        std::size_t m_Column = 0;
    };

    struct ScenePropertyRecord
    {
        std::string m_Name;
        Ant::Reflection::PropertyValue m_Value;
        SceneSourceLocation m_SourceLocation;
    };

    struct SceneComponentRecord
    {
        SceneObjectId m_Id;
        std::string m_TypeName;
        std::vector<ScenePropertyRecord> m_Properties;
        SceneSourceLocation m_SourceLocation;
    };

    struct SceneActorRecord
    {
        SceneObjectId m_Id;
        std::string m_TypeName = "Actor";
        std::string m_Label;
        std::vector<SceneComponentRecord> m_Components;
        SceneSourceLocation m_SourceLocation;
    };

    struct SceneDocument
    {
        int m_Version = 1;
        std::vector<SceneActorRecord> m_Actors;
        std::string m_SourceName;
    };
}
