#include "ProjectContext.h"

#include "Logging/Log.h"
#include "Misc/Result.h"
#include "IO/AtomicFileWriter.h"
#include "Misc/Guid.h"
#include "Serialization/Json.h"

#include <algorithm>
#include <fstream>
#include <set>

namespace Ant::Project
{
    ANT_DEFINE_LOG_CATEGORY_STATIC(LogProject, Log, VeryVerbose);

    static std::string ProjectPathText(const std::filesystem::path& path)
    {
        const auto text = path.u8string();
        return {text.begin(), text.end()};
    }

    ProjectContextOpenResult ProjectContext::Create(
        const std::filesystem::path& projectFile, std::string_view startupScene,
        std::span<const InitialProjectFile> additionalFiles)
    {
        namespace fs = std::filesystem;
        using Json = Ant::Json::Value;
        if (projectFile.extension() != ".antproject" || projectFile.stem().empty() || startupScene.empty())
            return { .m_ErrorMessage = "choose a .antproject filename for the new project" };
        const auto path = NormalizeProjectPath(projectFile);
        const auto root = path.parent_path();
        if (root.empty() || root == root.root_path())
            return { .m_ErrorMessage = "choose a dedicated project directory" };

        std::error_code error;
        if (fs::exists(path, error))
            return { .m_ErrorMessage = "a project already exists at " + ProjectPathText(path) };
        const bool rootExists = fs::exists(root, error);
        if (rootExists && !fs::is_empty(root, error))
            return { .m_ErrorMessage = "the project directory must be empty" };
        if (error)
            return { .m_ErrorMessage = error.message() };

        const auto name = path.stem().u8string();
        const auto descriptor = Ant::Json::TryWrite(Json::FromObject({
            {"FileVersion", Json::FromInt64(1)},
            {"Name", Json::FromString(std::string(name.begin(), name.end()))},
            {"EngineVersion", Json::FromString("0.2.0")},
            {"StartupScene", Json::FromString("asset://Game/Scenes/Startup.antscene")},
            {"ContentRoots", Json::FromArray({Json::FromObject({
                {"Name", Json::FromString("Game")}, {"Path", Json::FromString("Content")}})})},
            {"Modules", Json::FromArray({})}
        }), true);
        if (!descriptor)
            return { .m_ErrorMessage = descriptor.GetError().m_Message };
        const auto checked = ProjectDescriptor::LoadFromText(descriptor.GetValue(), root);
        if (!checked.IsValid())
            return { .m_ErrorMessage = checked.GetErrorMessage() };

        std::set<fs::path> roots{"Content"};
        std::set<fs::path> files{path.filename(),"Content/Scenes/Startup.antscene"};
        for (const auto& file : additionalFiles)
        {
            const auto& rel = file.m_RelativePath;
            if (rel.empty() || rel.has_root_path() || !rel.has_filename() || rel.lexically_normal() != rel ||
                std::ranges::any_of(rel, [](const auto& part) { return part == ".." || part == "."; }) ||
                rel.native().find(':') != fs::path::string_type::npos || !files.insert(rel).second)
                return { .m_ErrorMessage = "invalid or duplicate template path" };
            roots.insert(*rel.begin());
        }

        // An exclusive sibling directory owns every file written before publication.
        fs::create_directories(root.parent_path(), error);
        if (error)
            return { .m_ErrorMessage = error.message() };
        const auto stage = root.parent_path() / (".AntProject-" + Ant::Guid::NewGuid().ToString());
        if (!fs::create_directory(stage, error))
            return { .m_ErrorMessage = "could not reserve the project staging directory: " + error.message() };
        struct StageCleanup
        {
            fs::path m_Stage;
            const std::set<fs::path>& m_Files;
            ~StageCleanup()
            {
                std::error_code ignored;
                for (const auto& file : m_Files)
                {
                    fs::remove(m_Stage / file, ignored);
                    for (auto dir = file.parent_path(); !dir.empty(); dir = dir.parent_path())
                        fs::remove(m_Stage / dir, ignored);
                }
                fs::remove(m_Stage, ignored);
            }
        } cleanup{stage, files};

        fs::create_directories(stage / "Content/Scenes", error);
        if (error)
            return { .m_ErrorMessage = error.message() };
        const auto write = [](const fs::path& target, std::string_view bytes) {
            std::ofstream output(target, std::ios::binary);
            output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            output.close();
            return static_cast<bool>(output);
        };
        if (!write(stage / "Content/Scenes/Startup.antscene", startupScene) ||
            !write(stage / path.filename(), descriptor.GetValue()))
            return { .m_ErrorMessage = "could not write the initial project files" };

        for (const auto& file : additionalFiles)
        {
            const auto output = stage / file.m_RelativePath;
            fs::create_directories(output.parent_path(), error);
            if (error || fs::exists(output) || !write(output, file.m_Content))
                return { .m_ErrorMessage = "could not prepare a template file" };
        }

        if (!rootExists)
        {
            fs::rename(stage, root, error);
            if (error)
                return { .m_ErrorMessage = "could not publish the project: " + error.message() };
            return Open(path);
        }

        if (!fs::is_empty(root, error) || error)
            return { .m_ErrorMessage = "the project directory changed while creating the project" };
        // Prepare the descriptor first. The Content directory is an exclusive rename;
        // the descriptor is the final publication point for an existing root.
        auto publish = Ant::IO::AtomicFileWriter::Prepare({
            .m_TargetPath = path, .m_Content = descriptor.GetValue(),
            .m_Operation = Ant::IO::AtomicFileOperation::InstallIfAbsent,
        });
        if (!publish)
            return { .m_ErrorMessage = publish.GetError().m_Reason };
        auto published = roots.begin();
        const auto rollback = [&] {
            std::error_code ignored;
            while (published != roots.begin())
            {
                --published;
                fs::rename(root / *published, stage / *published, ignored);
            }
        };
        for (; published != roots.end(); ++published)
        {
            if (fs::exists(root / *published, error) || error)
            {
                rollback();
                return { .m_ErrorMessage = "the project directory changed during publication" };
            }
            fs::rename(stage / *published, root / *published, error);
            if (error)
            {
                rollback();
                return { .m_ErrorMessage = "could not publish the project content: " + error.message() };
            }
        }
        {
            auto committed = Ant::IO::AtomicFileWriter::Commit(std::move(publish.GetValue()));
            if (!committed.m_Result.IsCommitted())
            {
                if (committed.m_Result.m_Outcome != Ant::IO::AtomicFileOutcome::Indeterminate)
                    rollback();
                return { .m_ErrorMessage = committed.m_Result.m_Reason };
            }
            // Release the installed object's exclusive removal capability before reopening it.
        }
        return Open(path);
    }

    ProjectContextOpenResult ProjectContext::Open(const std::filesystem::path& projectFile)
    {
        ProjectDescriptorLoadResult descriptor = ProjectDescriptor::LoadFromFile(projectFile);
        if (!descriptor.IsValid())
        {
            ANT_LOG(
                LogProject,
                Error,
                "Failed to open project descriptor {}: {}",
                ProjectPathText(projectFile),
                descriptor.GetErrorMessage());
            return ProjectContextOpenResult{ .m_ErrorMessage = descriptor.GetErrorMessage() };
        }

        ProjectContext context;
        context.m_Descriptor = std::move(descriptor.m_Descriptor);
        context.m_DescriptorSource = std::move(descriptor.m_FileContent);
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
            ProjectPathText(context.m_ProjectFile),
            context.m_ContentRoots.size());
        return ProjectContextOpenResult{
            .m_Context = std::move(context),
            .m_bSuccess = true,
        };
    }

    Ant::Status ProjectContext::SetStartupScene(const std::filesystem::path& scene,
                                                 std::string_view openedSceneFingerprint)
    {
        using namespace Ant::IO;
        using Ant::Json::Value;
        namespace fs = std::filesystem;
        if (m_ProjectFile.empty() || m_DescriptorSource.empty() || scene.extension() != ".antscene")
            return Status::Failure("Open a saved level inside the project first");
        try
        {
            const auto mapped = MakeAssetPath(scene);
            if (!mapped.IsValid()) return Status::Failure(mapped.GetErrorMessage());
            const auto resolved = ResolveAssetPath(mapped.m_Path);
            if (!resolved.IsValid() || resolved.m_Path != NormalizeProjectPath(scene))
                return Status::Failure("This level does not map back to the same project file");
            std::ifstream input(resolved.m_Path, std::ios::binary);
            if (!input) return Status::Failure("The saved level cannot be read");
            const std::string content{std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>()};
            if (input.bad() || content.empty() ||
                AtomicFileWriter::ComputeFingerprint(content).ToHexString() != openedSceneFingerprint)
                return Status::Failure("The level changed on disk. Reopen it before setting the startup level.");

            auto source = Json::Parse(m_DescriptorSource, ProjectPathText(m_ProjectFile));
            if (!source) return Status::Failure("Cannot read the open project descriptor");
            auto fields = source.GetValue().GetObject();
            fields.insert_or_assign("StartupScene", Value::FromString(mapped.m_Path.ToString()));
            auto text = Json::Write(Value::FromObject(std::move(fields)), true);
            auto candidate = ProjectDescriptor::LoadFromText(text, m_ProjectRoot);
            if (!candidate.IsValid()) return Status::Failure(candidate.GetErrorMessage());
            auto write = AtomicFileWriter::Prepare({.m_TargetPath=m_ProjectFile, .m_Content=text,
                .m_Operation=AtomicFileOperation::ReplaceExisting});
            if (!write) return Status::Failure("Cannot update the project: " + write.GetError().m_Reason);
            if (write.GetValue().GetEvidence().m_Baseline.m_Content !=
                AtomicFileWriter::ComputeFingerprint(m_DescriptorSource))
                return Status::Failure("The project file was modified externally. Reopen the project first.");
            const auto saved = AtomicFileWriter::Commit(std::move(write.GetValue()));
            if (!saved.m_Result.IsCommitted()) return Status::Failure(saved.m_Result.m_Reason);
            m_DescriptorSource = std::move(text);
            m_Descriptor.m_StartupScene = std::move(candidate.m_Descriptor.m_StartupScene);
            return Status::Success();
        }
        catch (const std::exception& error)
        {
            return Status::Failure(std::string("Cannot set the startup level: ") + error.what());
        }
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
