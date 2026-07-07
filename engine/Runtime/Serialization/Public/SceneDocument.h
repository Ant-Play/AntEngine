#pragma once

#include "PropertyValue.h"
#include "SceneObjectId.h"

#include <string>
#include <vector>

namespace Ant::Serialization
{
    struct ScenePropertyRecord
    {
        std::string m_Name;
        Ant::Reflection::PropertyValue m_Value;
    };

    struct SceneComponentRecord
    {
        SceneObjectId m_Id;
        std::string m_TypeName;
        std::vector<ScenePropertyRecord> m_Properties;
    };

    struct SceneActorRecord
    {
        SceneObjectId m_Id;
        std::string m_TypeName = "Actor";
        std::string m_Label;
        std::vector<SceneComponentRecord> m_Components;
    };

    struct SceneDocument
    {
        int m_Version = 1;
        std::vector<SceneActorRecord> m_Actors;
    };
}
