#include "Logging/Log.h"

#include "HAL/Time.h"
#include "Logging/LogFormatter.h"
#include "Misc/Assert.h"

#include <algorithm>
#include <optional>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <utility>

namespace Ant::Core
{
    ANT_DEFINE_LOG_CATEGORY(LogCore, Log, VeryVerbose);

    namespace
    {
        struct LogRegistryState final
        {
            mutable std::mutex m_Mutex;
            std::vector<LogCategory*> m_Categories;
            std::unordered_map<std::string, LogVerbosity> m_Overrides;
            std::optional<LogVerbosity> m_GlobalOverride;
            std::unordered_map<std::string, bool> m_BreakOnLog;
        };

        LogRegistryState& GetLogRegistryState()
        {
            static LogRegistryState state;
            return state;
        }

        std::string ThreadIdToString()
        {
            std::ostringstream output;
            output << std::this_thread::get_id();
            return output.str();
        }

        bool HasRegisteredCategoryLocked(
            const LogRegistryState& state,
            std::string_view categoryName)
        {
            return std::any_of(
                state.m_Categories.begin(),
                state.m_Categories.end(),
                [categoryName](const LogCategory* category)
                {
                    return category != nullptr && category->GetName() == categoryName;
                });
        }

        LogVerbosity ResolveVerbosityLocked(
            const LogRegistryState& state,
            const LogCategory& category)
        {
            LogVerbosity effectiveVerbosity = category.GetVerbosity();
            if (const auto found = state.m_Overrides.find(std::string(category.GetName()));
                found != state.m_Overrides.end())
            {
                effectiveVerbosity = found->second;
            }

            if (state.m_GlobalOverride)
            {
                effectiveVerbosity = *state.m_GlobalOverride;
            }

            return effectiveVerbosity;
        }
    }

    void RegisterLogCategory(LogCategory& category)
    {
        LogRegistry::Get().RegisterCategory(category);
    }

    void UnregisterLogCategory(LogCategory& category) noexcept
    {
        LogRegistry::Get().UnregisterCategory(category);
    }

    LogRegistry& LogRegistry::Get()
    {
        static LogRegistry registry;
        return registry;
    }

    void LogRegistry::RegisterCategory(LogCategory& category)
    {
        LogRegistryState& state = GetLogRegistryState();
        std::scoped_lock lock(state.m_Mutex);
        if (std::find(state.m_Categories.begin(), state.m_Categories.end(), &category) ==
            state.m_Categories.end())
        {
            state.m_Categories.push_back(&category);
        }
    }

    void LogRegistry::UnregisterCategory(LogCategory& category)
    {
        LogRegistryState& state = GetLogRegistryState();
        std::scoped_lock lock(state.m_Mutex);
        state.m_Categories.erase(
            std::remove(state.m_Categories.begin(), state.m_Categories.end(), &category),
            state.m_Categories.end());
    }

    std::vector<LogCategorySnapshot> LogRegistry::GetCategorySnapshots() const
    {
        LogRegistryState& state = GetLogRegistryState();
        std::scoped_lock lock(state.m_Mutex);

        std::vector<LogCategorySnapshot> snapshots;
        snapshots.reserve(state.m_Categories.size());
        for (const LogCategory* category : state.m_Categories)
        {
            if (category == nullptr)
            {
                continue;
            }

            const std::string name(category->GetName());
            const bool bHasCategoryOverride = state.m_Overrides.find(name) != state.m_Overrides.end();
            const auto breakOnLog = state.m_BreakOnLog.find(name);
            snapshots.push_back(LogCategorySnapshot{
                .m_Name = name,
                .m_DefaultVerbosity = category->GetDefaultVerbosity(),
                .m_CurrentVerbosity = ResolveVerbosityLocked(state, *category),
                .m_CompileTimeVerbosity = category->GetCompileTimeVerbosity(),
                .m_bHasRuntimeOverride = bHasCategoryOverride || state.m_GlobalOverride.has_value(),
                .m_bBreakOnLog = breakOnLog != state.m_BreakOnLog.end() && breakOnLog->second,
            });
        }

        return snapshots;
    }

    bool LogRegistry::SetCategoryVerbosity(
        std::string_view categoryName,
        LogVerbosity verbosity)
    {
        LogRegistryState& state = GetLogRegistryState();
        std::scoped_lock lock(state.m_Mutex);
        if (!HasRegisteredCategoryLocked(state, categoryName))
        {
            return false;
        }

        state.m_Overrides[std::string(categoryName)] = verbosity;
        return true;
    }

    bool LogRegistry::ResetCategoryVerbosity(std::string_view categoryName)
    {
        LogRegistryState& state = GetLogRegistryState();
        std::scoped_lock lock(state.m_Mutex);
        if (!HasRegisteredCategoryLocked(state, categoryName))
        {
            return false;
        }

        state.m_Overrides.erase(std::string(categoryName));
        return true;
    }

    void LogRegistry::ResetAllCategoryVerbosity()
    {
        LogRegistryState& state = GetLogRegistryState();
        std::scoped_lock lock(state.m_Mutex);
        state.m_Overrides.clear();
    }

    void LogRegistry::SetGlobalVerbosityOverride(LogVerbosity verbosity)
    {
        LogRegistryState& state = GetLogRegistryState();
        std::scoped_lock lock(state.m_Mutex);
        state.m_GlobalOverride = verbosity;
    }

    void LogRegistry::ClearGlobalVerbosityOverride()
    {
        LogRegistryState& state = GetLogRegistryState();
        std::scoped_lock lock(state.m_Mutex);
        state.m_GlobalOverride.reset();
    }

    bool LogRegistry::SetBreakOnLog(std::string_view categoryName, bool bBreakOnLog)
    {
        LogRegistryState& state = GetLogRegistryState();
        std::scoped_lock lock(state.m_Mutex);
        if (!HasRegisteredCategoryLocked(state, categoryName))
        {
            return false;
        }

        const std::string name(categoryName);
        if (bBreakOnLog)
        {
            state.m_BreakOnLog[name] = true;
        }
        else
        {
            state.m_BreakOnLog.erase(name);
        }
        return true;
    }

    bool LogRegistry::ShouldBreakOnLog(const LogCategory& category) const
    {
        LogRegistryState& state = GetLogRegistryState();
        std::scoped_lock lock(state.m_Mutex);
        const auto found = state.m_BreakOnLog.find(std::string(category.GetName()));
        return found != state.m_BreakOnLog.end() && found->second;
    }

    void LogRegistry::SetVerbosityOverride(std::string_view categoryName, LogVerbosity verbosity)
    {
        LogRegistryState& state = GetLogRegistryState();
        std::scoped_lock lock(state.m_Mutex);
        state.m_Overrides[std::string(categoryName)] = verbosity;
    }

    void LogRegistry::ClearVerbosityOverride(std::string_view categoryName)
    {
        LogRegistryState& state = GetLogRegistryState();
        std::scoped_lock lock(state.m_Mutex);
        state.m_Overrides.erase(std::string(categoryName));
    }

    LogVerbosity LogRegistry::ResolveVerbosity(const LogCategory& category) const
    {
        LogRegistryState& state = GetLogRegistryState();
        std::scoped_lock lock(state.m_Mutex);
        return ResolveVerbosityLocked(state, category);
    }

    bool LogRegistry::IsSuppressed(const LogCategory& category, LogVerbosity verbosity) const
    {
        return verbosity > ResolveVerbosity(category) || verbosity > category.GetCompileTimeVerbosity();
    }

    Logger& Logger::Get()
    {
        static Logger logger;
        return logger;
    }

    Logger::Logger()
    {
        ResetToDefaultSinks();
    }

    void Logger::AddSink(Ant::SharedPtr<ILogSink> sink, LogBacklogReplay replay)
    {
        m_Redirector.AddSink(std::move(sink), replay == LogBacklogReplay::Replay);
    }

    void Logger::ClearSinks()
    {
        m_Redirector.ClearSinks();
    }

    void Logger::ResetToDefaultSinks()
    {
        m_Redirector.ResetToDefaultSinks();
    }

    void Logger::SerializeBacklog(ILogSink& sink) const
    {
        m_Redirector.SerializeBacklog(sink);
    }

    std::vector<LogRecord> Logger::SnapshotBacklog() const
    {
        return m_Redirector.SnapshotBacklog();
    }

    void Logger::Flush()
    {
        m_Redirector.Flush();
    }

    void Logger::Log(
        LogCategory& category,
        LogVerbosity verbosity,
        Ant::SourceLocation source,
        std::string message,
        LogFatalBehavior fatalBehavior)
    {
        LogRecord record;
        record.m_TimeSeconds = PlatformTime::Seconds();
        record.m_ThreadIdText = ThreadIdToString();
        record.m_Category = Ant::Name(category.GetName());
        record.m_Verbosity = verbosity;
        record.m_Source = source;
        record.m_Message = std::move(message);

        {
            std::scoped_lock lock(m_Mutex);
            record.m_Sequence = m_NextSequence++;
        }

        m_Redirector.Serialize(record);

        if (verbosity != LogVerbosity::Fatal && LogRegistry::Get().ShouldBreakOnLog(category))
        {
            Flush();
            Debug::CheckFailed(
                "ANT_LOG BreakOnLog",
                source,
                record.m_Message);
        }

        if (verbosity == LogVerbosity::Fatal)
        {
            Flush();
            if (fatalBehavior == LogFatalBehavior::TriggerAssertion)
            {
                Debug::CheckFailed(
                    "ANT_LOG Fatal",
                    source,
                    record.m_Message);
            }
        }
    }

    void Logger::LogStructured(
        LogCategory& category,
        LogVerbosity verbosity,
        Ant::SourceLocation source,
        std::string message,
        std::vector<LogField> fields)
    {
        LogRecord record;
        record.m_TimeSeconds = PlatformTime::Seconds();
        record.m_ThreadIdText = ThreadIdToString();
        record.m_Category = Ant::Name(category.GetName());
        record.m_Verbosity = verbosity;
        record.m_Source = source;
        record.m_Message = std::move(message);
        record.m_Fields = std::move(fields);

        {
            std::scoped_lock lock(m_Mutex);
            record.m_Sequence = m_NextSequence++;
        }

        m_Redirector.Serialize(record);

        if (verbosity != LogVerbosity::Fatal && LogRegistry::Get().ShouldBreakOnLog(category))
        {
            Flush();
            Debug::CheckFailed(
                "ANT_LOG BreakOnLog",
                source,
                record.m_Message);
        }

        if (verbosity == LogVerbosity::Fatal)
        {
            Flush();
            Debug::CheckFailed(
                "ANT_LOG Fatal",
                source,
                record.m_Message);
        }
    }
}
