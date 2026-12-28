#pragma once

#include "AssetId.h"
#include "AssetPath.h"
#include "AssetReference.h"
#include "AssetType.h"
#include "Cryptography/Sha256.h"
#include "Templates/SharedPtr.h"

#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace Ant::Asset
{
    struct AssetData final
    {
        AssetId m_Id;
        AssetPath m_Path;
        AssetType m_Type = AssetType::Unknown;
        std::filesystem::path m_SourceFile;
        std::string m_DisplayName;
        std::map<std::string, std::string> m_Tags;
        std::vector<AssetReference> m_Dependencies;
        bool m_bHasPersistentMetadata = false;
        std::string m_SourceContentError;
        Ant::Sha256Digest m_MaterialSourceDigest{};
        // Verified package bytes, absent for authoring entries.
        Ant::SharedPtr<const std::string> m_StagedContent;
        // Manifest-indexed entries are materialized by the verified package decoder.
        bool m_bPackageEntry = false;
    };
}
