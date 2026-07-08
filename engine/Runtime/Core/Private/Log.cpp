#include "Logging/Log.h"

#include "HAL/Time.h"
#include "Logging/LogFormatter.h"

#include <sstream>
#include <thread>
#include <unordered_map>
#include <utility>

namespace Ant::Core
{
    ANT_DEFINE_LOG_CATEGORY(LogCore, Log, VeryVerbose);

    namespace
    {
        constexpr std::size_t MaxBacklogRecords = 128;

        struct LogRegistryState final
        {
            mutable std::mutex m_Mutex;
            std::unordered_map<std::string, LogVerbosity> m_Overrides;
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
    }

    LogRegistry& LogRegistry::Get()
    {
        static LogRegistry registry;
        return registry;
    }

    void LogRegistry::RegisterCategory(LogCategory& category)
    {
        (void)category;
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
        if (const auto found = state.m_Overrides.find(std::string(category.GetName()));
            found != state.m_Overrides.end())
        {
            return found->second;
        }

        return category.GetVerbosity();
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
        std::vector<LogRecord> backlog;
        Ant::SharedPtr<ILogSink> sinkToReplay = sink;
        {
            std::scoped_lock lock(m_Mutex);
            if (replay == LogBacklogReplay::Replay)
            {
                backlog = m_Backlog;
            }
            m_Sinks.push_back(std::move(sink));
        }

        for (const LogRecord& record : backlog)
        {
            sinkToReplay->Serialize(record);
        }
    }

    void Logger::ClearSinks()
    {
        std::scoped_lock lock(m_Mutex);
        m_Sinks.clear();
    }

    void Logger::ResetToDefaultSinks()
    {
        std::scoped_lock lock(m_Mutex);
        m_Sinks.clear();
        m_Sinks.push_back(MakeConsoleLogSink());
    }

    void Logger::SerializeBacklog(ILogSink& sink) const
    {
        std::scoped_lock lock(m_Mutex);
        for (const LogRecord& record : m_Backlog)
        {
            sink.Serialize(record);
        }
    }

    void Logger::Flush()
    {
        std::vector<Ant::SharedPtr<ILogSink>> sinks;
        {
            std::scoped_lock lock(m_Mutex);
            sinks = m_Sinks;
        }

        for (const Ant::SharedPtr<ILogSink>& sink : sinks)
        {
            sink->Flush();
        }
    }

    void Logger::Log(
        LogCategory& category,
        LogVerbosity verbosity,
        Ant::SourceLocation source,
        std::string message)
    {
        LogRecord record;
        record.m_TimeSeconds = PlatformTime::Seconds();
        record.m_ThreadIdText = ThreadIdToString();
        record.m_Category = Ant::Name(category.GetName());
        record.m_Verbosity = verbosity;
        record.m_Source = source;
        record.m_Message = std::move(message);

        std::vector<Ant::SharedPtr<ILogSink>> sinks;
        {
            std::scoped_lock lock(m_Mutex);
            record.m_Sequence = m_NextSequence++;
            m_Backlog.push_back(record);
            if (m_Backlog.size() > MaxBacklogRecords)
            {
                m_Backlog.erase(m_Backlog.begin());
            }
            sinks = m_Sinks;
        }

        for (const Ant::SharedPtr<ILogSink>& sink : sinks)
        {
            sink->Serialize(record);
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
