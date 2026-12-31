#pragma once

#include "AssetReference.h"

#include <filesystem>
#include <string>
#include <vector>

namespace Ant::Project
{
    struct ProjectContentRoot final
    {
        std::string m_Name;
        std::filesystem::path m_Path;
    };

    struct ProjectDescriptorLoadResult;

    struct ProjectDescriptor final
    {
        int m_FileVersion = 1;
        std::string m_Name;
        std::string m_EngineVersion;
        std::vector<ProjectContentRoot> m_ContentRoots;
        Ant::Asset::AssetReference m_StartupScene;
        std::vector<std::string> m_Modules;

        [[nodiscard]] static ProjectDescriptorLoadResult LoadFromFile(const std::filesystem::path& path);
        [[nodiscard]] static ProjectDescriptorLoadResult LoadFromText(
            const std::string& text,
            std::filesystem::path projectDirectory = {});
    };

    struct ProjectDescriptorLoadResult final
    {
        ProjectDescriptor m_Descriptor;
        std::string m_FileContent; // Exact bytes parsed by LoadFromFile, for optimistic writes.
        bool m_bSuccess = false;
        std::string m_ErrorMessage;

        [[nodiscard]] bool IsValid() const noexcept { return m_bSuccess; }
        [[nodiscard]] const std::string& GetErrorMessage() const noexcept { return m_ErrorMessage; }
    };
}
