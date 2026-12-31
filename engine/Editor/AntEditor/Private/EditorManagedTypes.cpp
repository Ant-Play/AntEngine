#include "EditorManagedTypes.h"

#include "GameBuild.h"
#include "Logging/Log.h"
#include "ManagedScriptBackend.h"
#include "ProjectContext.h"

#include <chrono>
#include <exception>
#include <stdexcept>
#include <utility>

namespace Ant::Editor
{
    ANT_DEFINE_LOG_CATEGORY_STATIC(LogEditorManagedTypes, Log, VeryVerbose);
    using Clock = std::chrono::steady_clock;

    EditorManagedTypes::Result EditorManagedTypes::Build(const Source& source)
    {
        const auto start = Clock::now();
        Result result;
        try
        {
            if (source.file.empty())
                throw std::runtime_error("Open a project before refreshing managed types.");
            const auto profile = GameBuild::CookProfile::Load(source.file);
            if (!profile.m_Managed)
            {
                result.schema.emplace();
                return result;
            }
            const auto cache = Project::NormalizeProjectPath(GameBuild::DefaultCacheDirectory(source.root));
            const auto managed = Project::NormalizeProjectPath(cache / "Managed");
            if (!Project::IsPathInsideDirectory(cache, source.root) ||
                !Project::IsPathInsideDirectory(managed, cache) ||
                Project::IsPathInsideDirectory(managed, source.root / "Game"))
                throw std::runtime_error("The managed build cache must stay in the project's Saved directory.");

            const auto& options = *profile.m_Managed;
            if (source.loadPrior)
                if (const auto previous = GameBuild::LastManagedComponentSchema(options, cache))
                    result.schema = Script::LoadManagedComponentSchema(*previous);

            auto built = GameBuild::PublishManagedGame(options, source.root, cache);
            auto schema = Script::LoadManagedComponentSchema(built.m_Schema);
            // The publisher checks project files and SDK inputs. The cook profile
            // can independently change the entry assembly during a long publish.
            const auto current = GameBuild::CookProfile::Load(source.file);
            if (!current.m_Managed || current.m_Managed->m_Project != options.m_Project ||
                current.m_Managed->m_Assembly != options.m_Assembly ||
                current.m_Managed->m_Inputs != options.m_Inputs)
            {
                result.schema.reset();
                throw std::runtime_error("The managed build settings changed during compilation.");
            }
            // Only a live Play request may warm the host. Inspector-only
            // builds, cancelled games and stale publications leave it alone.
            if (const auto requested = source.playRequested.lock(); requested && requested->load() &&
                GameBuild::IsManagedPublishCurrent(options, source.root, cache, built) && requested->load())
            {
                const auto begin = Clock::now();
                if (Script::TryPrepareManagedHost(built.m_RuntimeConfig, source.root))
                    ANT_LOG(LogEditorManagedTypes, Display, "Play runtime prepared ms={:.3f}",
                        std::chrono::duration<double, std::milli>(Clock::now()-begin).count());
            }
            result.schema = std::move(schema);
            result.cacheHit = built.m_bCacheHit;
            result.build = std::make_shared<GameBuild::ManagedPublishResult>(std::move(built));
        }
        catch (const std::exception& error)
        {
            result.error = std::string("Managed types could not be refreshed. Fix the C# project or .NET SDK and refresh again. ") +
                error.what();
        }
        result.elapsedMs = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
        return result;
    }

    EditorManagedTypes::EditorManagedTypes(Builder builder) : m_Build(std::move(builder)) {}

    void EditorManagedTypes::Reset()
    {
        // Releasing a running std::async future would join the compiler here.
        // Drain its result later without installing it, even on A -> B -> A.
        m_Current = false;
        SetPlayRequested(false);
        m_PlayRequested.reset();
        m_Next.reset();
        m_Schema = {};
        m_Prepared.reset();
        m_Error.clear();
        m_ElapsedMs = 0;
        m_CacheHit.reset();
        m_Checked = false;
    }

    void EditorManagedTypes::Accept(Result result)
    {
        // Keep the last verified declarations available if a refresh failed.
        if (result.schema)
            m_Schema = std::move(*result.schema);
        m_Prepared = std::move(result.build);
        m_Error = std::move(result.error);
        m_CacheHit = result.cacheHit;
        m_ElapsedMs = result.elapsedMs;
        m_Checked = true;
    }

    void EditorManagedTypes::Advance(bool wait)
    {
        if (m_Active.valid())
        {
            if (!wait && m_Active.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
                return;
            const bool publish = std::exchange(m_Current, false);
            try
            {
                auto completed = m_Active.get();
                if (publish)
                    Accept(std::move(completed));
            }
            catch (const std::exception& error)
            {
                if (publish)
                    Accept({.error = error.what()});
            }
        }
        if (!m_Next)
            return;
        auto source = std::move(*m_Next);
        m_Next.reset();
        try
        {
            m_Active = std::async(std::launch::async, m_Build, std::move(source));
            m_Current = true;
        }
        catch (const std::exception& error)
        {
            Accept({.error = error.what()});
        }
    }

    void EditorManagedTypes::Poll()
    {
        if (m_Active.valid())
            Advance(false);
    }

    void EditorManagedTypes::Request(const std::filesystem::path& file,
        const std::filesystem::path& root, bool refresh)
    {
        if (!refresh && (Pending() || m_Checked))
            return;

        // Deduplicate inspector requests. An explicit refresh supersedes active
        // work and keeps only the most recent request.
        SetPlayRequested(false);
        m_PlayRequested = std::make_shared<std::atomic_bool>(false);
        m_Next.emplace(Source{file, root, m_Schema.m_Types.empty(), m_PlayRequested});
        m_CacheHit.reset();
        m_ElapsedMs = 0;
        m_Current = false;
        Advance(false);
    }

    void EditorManagedTypes::Require(const std::filesystem::path& file,
        const std::filesystem::path& root, bool refresh)
    {
        // Command-line queries, legacy imports and authoring commands must see
        // the finished result even when a panel has already requested it.
        if (!refresh && !Pending() && m_Checked)
            return;
        if (Pending() && !refresh)
        {
            while (Pending())
                Advance(true);
            return;
        }
        SetPlayRequested(false);
        m_Next.reset();
        m_Current = false;
        if (m_Active.valid())
            Advance(true);
        Accept(m_Build({file, root, m_Schema.m_Types.empty()}));
    }
}
