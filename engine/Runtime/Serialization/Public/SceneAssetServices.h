#pragma once

#include "AssetImporter.h"
#include "AssetRegistry.h"
#include "SceneSerializer.h"

namespace Ant::Serialization
{
    // The frozen registry and catalog must outlive borrowers returned by these functions.
    [[nodiscard]] Ant::Asset::AssetImporter CreateRuntimeAssetImporter(
        SceneValidationServices services);
    [[nodiscard]] Ant::Asset::AssetDependencyExtractorRegistrationResult RegisterSceneDependencyExtractor(
        Ant::Asset::AssetRegistry& registry,
        SceneValidationServices services);
    [[nodiscard]] Ant::Asset::AssetDependencyExtractorRegistrationResult RegisterMaterialDependencyExtractor(
        Ant::Asset::AssetRegistry& registry);

    [[nodiscard]] SceneDocumentPreparationResult PrepareSceneAssetDocument(
        std::span<const std::byte> bytes,
        const Ant::Asset::AssetId& assetId,
        SceneValidationServices services,
        std::string sourceName = {});
}
