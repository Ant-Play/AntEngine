#pragma once

#include "AssetReference.h"
#include "MaterialAsset.h"
#include "Math/Color.h"
#include "SerializationDiagnostics.h"

#include <string>

namespace Ant::Serialization
{
    struct MaterialAssetDocument
    {
        std::string m_DebugName;
        Ant::Math::LinearColor m_BaseColor = Ant::Math::LinearColor(1.0f, 0.85f, 0.25f, 1.0f);
        Ant::Asset::AssetReference m_AlbedoTexture;
        Ant::Asset::MaterialSurfaceParameters m_Surface;
        Ant::Asset::AssetReference m_NormalTexture;
        Ant::Asset::AssetReference m_OrmTexture;
        Ant::Asset::AssetReference m_Parent;
        Ant::Asset::MaterialOverride m_Overrides = Ant::Asset::MaterialOverride::None;
        // Version 16 authoring metadata is stripped from the cooked material.
        std::string m_EditorGraph;
    };

    struct MaterialAssetLoadResult
    {
        MaterialAssetDocument m_Document;
        SerializationDiagnostics m_Diagnostics;
    };
}
