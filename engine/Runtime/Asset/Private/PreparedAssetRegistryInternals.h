#pragma once

#include "AssetRegistry.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace Ant::Asset
{
    enum class RegistryPublicationPhase : std::uint8_t
    {
        Unpaired,
        Paired,
        Permitted,
        DirectPublished,
        Consumed,
    };

    struct PreparedAssetRegistryPublication::State final
    {
        using PairedManagerDetachCallback = void (*)(void*, State*) noexcept;

        ~State() noexcept;

        AssetRegistry* m_Destination = nullptr;
        std::uint64_t m_CapturedRevision = 0;
        std::uint64_t m_CapturedConfigurationRevision = 0;
        std::uint64_t m_PublishedRevision = 0;
        std::vector<AssetData> m_Assets;
        std::vector<AssetDiagnostic> m_Diagnostics;
        std::map<std::string, std::size_t> m_ByPath;
        std::map<AssetId, std::size_t> m_ById;
        std::map<AssetType, std::vector<std::size_t>> m_ByType;
        std::vector<std::byte> m_AuthoritativeContent;
        std::optional<AssetId> m_AuthoritativeAssetId;
        std::optional<AssetPath> m_AuthoritativeAssetPath;
        void* m_PairedManagerPlan = nullptr;
        PairedManagerDetachCallback m_PairedManagerDetach = nullptr;
        RegistryPublicationPhase m_Phase = RegistryPublicationPhase::Unpaired;
        bool m_bFullScan = false;
        bool m_bMaterialUpdate = false;
    };
}
