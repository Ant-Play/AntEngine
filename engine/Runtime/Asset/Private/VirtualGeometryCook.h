#pragma once

#include "StaticMeshAsset.h"
#include "VirtualAsset.h"

namespace Ant::Asset
{
    [[nodiscard]] StaticMeshAsset BuildVirtualGeometry(
        const StaticMeshAsset& mesh, VirtualAssetIndex& index, std::string& pages, std::stop_token stop);
    [[nodiscard]] std::uint32_t WriteVirtualPage(
        VirtualAssetIndex& index, std::string& payload, std::string_view page);
    void WriteVirtualUInt(std::string& output, std::uint32_t value);
}
