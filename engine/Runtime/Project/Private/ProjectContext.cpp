#include "ProjectContext.h"

#include "Logging/Log.h"
#include "Misc/Result.h"

#include <algorithm>

namespace Ant::Project
{
    ANT_DEFINE_LOG_CATEGORY_STATIC(LogProject, Log, VeryVerbose);

    ProjectContextOpenResult ProjectContext::Open(const std::filesystem::path& projectFile)
    {
        ProjectDescriptorLoadResult descriptor = ProjectDescriptor::LoadFromFile(projectFile);
        if (!descriptor.IsValid())
        {
            ANT_LOG(
                LogProject,
                Error,
                "Failed to open project descriptor {}: {}",
                projectFile.string(),
                descriptor.GetErrorMessage());
            return ProjectContextOpenResult{ .m_ErrorMessage = descriptor.GetErrorMessage() };
        }

        ProjectContext context;
        context.m_Descriptor = std::move(descriptor.m_Descriptor);
        context.m_ProjectFile = NormalizeProjectPath(projectFile);
        context.m_ProjectRoot = context.m_ProjectFile.parent_path();
        if (context.m_ProjectRoot.empty())
        {
            return { .m_ErrorMessage = "could not resolve project directory" };
        }
        context.m_ContentRoots.reserve(context.m_Descriptor.m_ContentRoots.size());
        for (const ProjectContentRoot& root : context.m_Descriptor.m_ContentRoots)
        {
            const auto resolved = NormalizeProjectPath(context.m_ProjectRoot / root.m_Path);
            if (!IsPathInsideDirectory(resolved, context.m_ProjectRoot))
            {
                return { .m_ErrorMessage = "could not resolve content root within the project: " + root.m_Name };
            }
            context.m_ContentRoots.push_back(ProjectContentRoot{
                .m_Name = root.m_Name,
                .m_Path = resolved,
            });
        }

        ANT_LOG(
            LogProject,
            Verbose,
            "Opened project {} from {} with {} content roots",
            context.m_Descriptor.m_Name,
            context.m_ProjectFile.string(),
            context.m_ContentRoots.size());
        return ProjectContextOpenResult{
            .m_Context = std::move(context),
            .m_bSuccess = true,
        };
    }

    const ProjectDescriptor& ProjectContext::GetDescriptor() const noexcept
    {
        return m_Descriptor;
    }

    const std::string& ProjectContext::GetProjectName() const noexcept
    {
        return m_Descriptor.m_Name;
    }

    const std::filesystem::path& ProjectContext::GetProjectFile() const noexcept
    {
        return m_ProjectFile;
    }

    const std::filesystem::path& ProjectContext::GetProjectRoot() const noexcept
    {
        return m_ProjectRoot;
    }

    const std::vector<ProjectContentRoot>& ProjectContext::GetContentRoots() const noexcept
    {
        return m_ContentRoots;
    }

    ProjectPathResolveResult ProjectContext::ResolveAssetPath(const Ant::Asset::AssetPath& path) const
    {
        if (!path.IsValid())
        {
            return ProjectPathResolveResult{ .m_ErrorMessage = "invalid asset path" };
        }

        const auto root = std::find_if(
            m_ContentRoots.begin(),
            m_ContentRoots.end(),
            [&](const ProjectContentRoot& contentRoot)
            {
                return contentRoot.m_Name == path.GetRootName();
            });

        if (root == m_ContentRoots.end())
        {
            return ProjectPathResolveResult{ .m_ErrorMessage = "unknown asset root '" + path.GetRootName() + "'" };
        }

        const std::filesystem::path resolved =
            NormalizeProjectPath(root->m_Path / std::filesystem::path(path.GetRelativePath()));
        if (!IsPathInsideDirectory(resolved, root->m_Path))
        {
            return ProjectPathResolveResult{ .m_ErrorMessage = "asset path escapes content root" };
        }

        return ProjectPathResolveResult{
            .m_Path = resolved,
            .m_bSuccess = true,
        };
    }

    ProjectAssetPathResult ProjectContext::MakeAssetPath(const std::filesystem::path& path) const
    {
        const std::filesystem::path normalized = NormalizeProjectPath(path);
        for (const ProjectContentRoot& root : m_ContentRoots)
        {
            if (!IsPathInsideDirectory(normalized, root.m_Path))
            {
                continue;
            }

            std::error_code error;
            const auto relative = std::filesystem::relative(normalized, root.m_Path, error);
            if (error)
            {
                return { .m_ErrorMessage = "could not map filesystem path to content root: " + error.message() };
            }
            Ant::Result<Ant::Asset::AssetPath, std::string> assetPath =
                Ant::Asset::AssetPath::FromRootAndRelativePath(root.m_Name, relative.generic_string());
            if (!assetPath.HasValue())
            {
                return ProjectAssetPathResult{ .m_ErrorMessage = assetPath.GetError() };
            }
            return ProjectAssetPathResult{
                .m_Path = assetPath.GetValue(),
                .m_bSuccess = true,
            };
        }

        return ProjectAssetPathResult{ .m_ErrorMessage = "filesystem path is outside all content roots" };
    }
}
