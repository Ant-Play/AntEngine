#pragma once

#include "ProjectDescriptor.h"
#include "Misc/Result.h"
#include "ProjectPaths.h"

#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Ant::Project
{
    struct ProjectContextOpenResult;

    struct InitialProjectFile final
    {
        std::filesystem::path m_RelativePath;
        std::string m_Content;
    };

    class ProjectContext final
    {
    public:
        [[nodiscard]] static ProjectContextOpenResult Open(const std::filesystem::path& projectFile);
        [[nodiscard]] static ProjectContextOpenResult Create(
            const std::filesystem::path& projectFile, std::string_view startupScene,
            std::span<const InitialProjectFile> additionalFiles = {});

        // Update only StartupScene. Fails if the project or level no longer matches the open files.
        [[nodiscard]] Ant::Status SetStartupScene(const std::filesystem::path& scene,
                                                  std::string_view openedSceneFingerprint);
        [[nodiscard]] const ProjectDescriptor& GetDescriptor() const noexcept;
        [[nodiscard]] const std::string& GetProjectName() const noexcept;
        [[nodiscard]] const std::filesystem::path& GetProjectFile() const noexcept;
        [[nodiscard]] const std::filesystem::path& GetProjectRoot() const noexcept;
        [[nodiscard]] const std::vector<ProjectContentRoot>& GetContentRoots() const noexcept;

        [[nodiscard]] ProjectPathResolveResult ResolveAssetPath(const Ant::Asset::AssetPath& path) const;
        [[nodiscard]] ProjectAssetPathResult MakeAssetPath(const std::filesystem::path& path) const;

    private:
        ProjectDescriptor m_Descriptor;
        std::string m_DescriptorSource;
        std::filesystem::path m_ProjectFile;
        std::filesystem::path m_ProjectRoot;
        std::vector<ProjectContentRoot> m_ContentRoots;
    };

    struct ProjectContextOpenResult final
    {
        ProjectContext m_Context;
        bool m_bSuccess = false;
        std::string m_ErrorMessage;

        [[nodiscard]] bool IsValid() const noexcept { return m_bSuccess; }
        [[nodiscard]] const std::string& GetErrorMessage() const noexcept { return m_ErrorMessage; }
    };
}
