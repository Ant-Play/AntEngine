#pragma once

#include "Logging/LogCategory.h"
#include "Logging/LogRegistry.h"
#include "Logging/LogRedirector.h"
#include "Logging/LogSink.h"
#include "Misc/Format.h"
#include "Templates/SharedPtr.h"

#include <filesystem>
#include <mutex>
#include <vector>

namespace Ant::Core
{
    ANT_DECLARE_LOG_CATEGORY_EXTERN(LogCore, Log, VeryVerbose);

    enum class LogBacklogReplay
    {
        NewRecordsOnly,
        Replay,
    };

    enum class LogFatalBehavior
    {
        TriggerAssertion,
        RecordOnly,
    };

    class Logger
    {
    public:
        static Logger& Get();

        void AddSink(
            Ant::SharedPtr<ILogSink> sink,
            LogBacklogReplay replay = LogBacklogReplay::NewRecordsOnly);
        void ClearSinks();
        void ResetToDefaultSinks();
        void SerializeBacklog(ILogSink& sink) const;
        [[nodiscard]] std::vector<LogRecord> SnapshotBacklog() const;
        void Flush();
        void Log(
            LogCategory& category,
            LogVerbosity verbosity,
            Ant::SourceLocation source,
            std::string message,
            LogFatalBehavior fatalBehavior = LogFatalBehavior::TriggerAssertion);
        void LogStructured(
            LogCategory& category,
            LogVerbosity verbosity,
            Ant::SourceLocation source,
            std::string message,
            std::vector<LogField> fields);

    private:
        Logger();

        mutable std::mutex m_Mutex;
        LogRedirector m_Redirector;
        std::uint64_t m_NextSequence = 1;
    };

    class RingBufferLogSink final : public ILogSink
    {
    public:
        explicit RingBufferLogSink(std::size_t capacity);
        void Serialize(const LogRecord& record) override;
        [[nodiscard]] bool CanUseDuringFatal() const noexcept override { return false; }
        [[nodiscard]] std::vector<LogRecord> Snapshot() const;

    private:
        mutable std::mutex m_Mutex;
        std::vector<LogRecord> m_Records;
        std::size_t m_Capacity = 0;
    };

    [[nodiscard]] Ant::SharedPtr<ILogSink> MakeConsoleLogSink();
    [[nodiscard]] Ant::SharedPtr<ILogSink> MakeDebuggerLogSink();
    [[nodiscard]] Ant::SharedPtr<ILogSink> MakeFileLogSink(std::filesystem::path path);
    [[nodiscard]] Ant::SharedPtr<RingBufferLogSink> MakeRingBufferLogSink(std::size_t capacity);
}

#define ANT_LOG(CategoryName, Verbosity, format, ...)                                              \
    do                                                                                             \
    {                                                                                              \
        if (!::Ant::Core::LogRegistry::Get().IsSuppressed(                                         \
                CategoryName,                                                                      \
                ::Ant::Core::LogVerbosity::Verbosity))                                             \
        {                                                                                          \
            ::Ant::Core::Logger::Get().Log(                                                        \
                CategoryName,                                                                      \
                ::Ant::Core::LogVerbosity::Verbosity,                                             \
                ::Ant::SourceLocation::Current(),                                                  \
                ::Ant::Core::FormatCoreMessage(format __VA_OPT__(, ) __VA_ARGS__));                \
        }                                                                                          \
    } while (false)

#define ANT_CLOG(Condition, CategoryName, Verbosity, format, ...)                                  \
    do                                                                                             \
    {                                                                                              \
        if (!::Ant::Core::LogRegistry::Get().IsSuppressed(                                         \
                CategoryName,                                                                      \
                ::Ant::Core::LogVerbosity::Verbosity))                                             \
        {                                                                                          \
            if (Condition)                                                                         \
            {                                                                                      \
                ::Ant::Core::Logger::Get().Log(                                                    \
                    CategoryName,                                                                  \
                    ::Ant::Core::LogVerbosity::Verbosity,                                         \
                    ::Ant::SourceLocation::Current(),                                              \
                    ::Ant::Core::FormatCoreMessage(format __VA_OPT__(, ) __VA_ARGS__));            \
            }                                                                                      \
        }                                                                                          \
    } while (false)
