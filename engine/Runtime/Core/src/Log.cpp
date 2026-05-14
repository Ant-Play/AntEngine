#include <Ant/Core/Log.h>

#include <Ant/Core/Time.h>

#include <iostream>
#include <memory>
#include <utility>

namespace Ant::Core
{
    ANT_DEFINE_LOG_CATEGORY(LogCore, Log, VeryVerbose);

    std::string_view ToString(LogVerbosity verbosity) noexcept
    {
        switch (verbosity)
        {
        case LogVerbosity::Fatal:
            return "Fatal";
        case LogVerbosity::Error:
            return "Error";
        case LogVerbosity::Warning:
            return "Warning";
        case LogVerbosity::Display:
            return "Display";
        case LogVerbosity::Log:
            return "Log";
        case LogVerbosity::Verbose:
            return "Verbose";
        case LogVerbosity::VeryVerbose:
            return "VeryVerbose";
        }

        return "Unknown";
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

    void Logger::AddSink(std::shared_ptr<ILogSink> sink)
    {
        std::scoped_lock lock(m_Mutex);
        m_Sinks.push_back(std::move(sink));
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
        m_Sinks.push_back(std::make_shared<ConsoleLogSink>());
    }

    void Logger::Log(
        LogCategory& category,
        LogVerbosity verbosity,
        const char* file,
        int line,
        std::string message)
    {
        LogRecord record;
        record.Category = std::string(category.GetName());
        record.Verbosity = verbosity;
        record.Message = std::move(message);
        record.File = file;
        record.Line = line;
        record.TimeSeconds = PlatformTime::Seconds();

        std::vector<std::shared_ptr<ILogSink>> sinks;
        {
            std::scoped_lock lock(m_Mutex);
            sinks = m_Sinks;
        }

        for (const std::shared_ptr<ILogSink>& sink : sinks)
        {
            sink->Serialize(record);
        }

        if (verbosity == LogVerbosity::Fatal)
        {
            Debug::CheckFailed("ANT_LOG Fatal", file, line, record.Message);
        }
    }

    void ConsoleLogSink::Serialize(const LogRecord& record)
    {
        std::ostream& stream =
            (record.Verbosity <= LogVerbosity::Warning) ? std::cerr : std::cout;
        stream << "[" << ToString(record.Verbosity) << "][" << record.Category << "] "
               << record.Message << '\n';
    }
}
