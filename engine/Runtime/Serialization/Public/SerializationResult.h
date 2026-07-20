#pragma once

#include "SceneDocument.h"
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

    struct SceneDocumentLoadResult
    {
        SceneDocument m_Document;
        SerializationDiagnostics m_Diagnostics;
    };

    struct SceneLoadResult
    {
        bool m_bPublished = false;
        SceneDocument m_Document;
        SceneObjectRemap m_Remap;
        SerializationDiagnostics m_Diagnostics;
    };

    struct AssetSaveResult
    {
        std::string m_Text;
        SerializationDiagnostics m_Diagnostics;
    };
}
