#pragma once

#include "SceneDocument.h"
#include "LegacySceneDocument.h"
#include "LegacySceneObjectId.h"
#include "SerializationDiagnostics.h"

#include <string>

namespace Ant::Serialization
{
    enum class SceneSaveStatus
    {
        Saved,
        InvalidSceneId,
        CaptureFailed,
        ValidationFailed,
        WriteFailed,
        AllocationFailed,
    };

    struct SceneSaveResult
    {
        SceneSaveStatus m_Status = SceneSaveStatus::WriteFailed;
        std::string m_Text;
        SerializationDiagnostics m_Diagnostics;

        [[nodiscard]] bool HasValue() const noexcept
        {
            return m_Status == SceneSaveStatus::Saved;
        }
    };

    struct SceneDocumentLoadResult
    {
        LegacySceneDocument m_Document;
        SerializationDiagnostics m_Diagnostics;
    };

    struct SceneLoadResult
    {
        bool m_bPublished = false;
        LegacySceneDocument m_Document;
        SceneObjectRemap m_Remap;
        SerializationDiagnostics m_Diagnostics;
    };

    struct AssetSaveResult
    {
        std::string m_Text;
        SerializationDiagnostics m_Diagnostics;
    };
}
