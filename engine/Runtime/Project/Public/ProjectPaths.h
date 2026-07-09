#pragma once

#include "AssetPath.h"
#include "ProjectDescriptor.h"

#include <filesystem>
#include <string>

namespace Ant::Project
{
    struct ProjectPathResolveResult final
    {
        std::filesystem::path m_Path;
        bool m_bSuccess = false;
        std::string m_ErrorMessage;

        [[nodiscard]] bool IsValid() const noexcept { return m_bSuccess; }
        [[nodiscard]] const std::string& GetErrorMessage() const noexcept { return m_ErrorMessage; }
    };

    struct ProjectAssetPathResult final
    {
        Ant::Asset::AssetPath m_Path;
        bool m_bSuccess = false;
        std::string m_ErrorMessage;

        [[nodiscard]] bool IsValid() const noexcept { return m_bSuccess; }
        [[nodiscard]] const std::string& GetErrorMessage() const noexcept { return m_ErrorMessage; }
    };

    [[nodiscard]] std::filesystem::path NormalizeProjectPath(const std::filesystem::path& path);
    [[nodiscard]] bool IsPathInsideDirectory(
        const std::filesystem::path& path,
        const std::filesystem::path& directory);
}
