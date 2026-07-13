#pragma once

#include "AssetImporter.h"
#include "SceneDocument.h"
#include "SerializationResult.h"
#include "Templates/SharedPtr.h"

#include <utility>

namespace Ant::Sandbox
{
    inline Ant::Asset::AssetImportResult MakeSandboxSceneImportResult(
        const Ant::Asset::AssetData& data,
        Ant::Serialization::SceneLoadResult loadResult)
    {
        if (loadResult.m_Diagnostics.HasErrors())
        {
            return Ant::Asset::AssetImportResult{
                .m_ErrorMessage = "failed to load scene document",
            };
        }

        Ant::Asset::LoadedAsset loaded;
        loaded.m_Data = data;
        loaded.m_Type = Ant::Asset::AssetType::Scene;
        loaded.m_SceneDocument = Ant::MakeShared<Ant::Serialization::SceneDocument>(
            std::move(loadResult.m_Document));
        return Ant::Asset::AssetImportResult{
            .m_bSuccess = true,
            .m_LoadedAsset = std::move(loaded),
        };
    }
}
