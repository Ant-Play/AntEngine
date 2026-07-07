#pragma once

#include "SceneObjectId.h"
#include "SerializationDiagnostics.h"

#include <string>

namespace Ant::Serialization
{
    struct SceneSaveResult
    {
        std::string m_Text;
        SerializationDiagnostics m_Diagnostics;
    };

    struct SceneLoadResult
    {
        SceneObjectRemap m_Remap;
        SerializationDiagnostics m_Diagnostics;
    };

    struct AssetSaveResult
    {
        std::string m_Text;
        SerializationDiagnostics m_Diagnostics;
    };
}
