#pragma once

#include <Ant/Core/Assert.h>
#include <Ant/Core/LogCategory.h>
#include <Ant/Core/LogSink.h>

#include <memory>
#include <mutex>
#include <vector>

namespace Ant::Core
{
    ANT_DECLARE_LOG_CATEGORY_EXTERN(LogCore, Log, VeryVerbose);

    class Logger
    {
    public:
        static Logger& Get();

        void AddSink(std::shared_ptr<ILogSink> sink);
        void ClearSinks();
        void ResetToDefaultSinks();
        void Log(
            LogCategory& category,
            LogVerbosity verbosity,
            const char* file,
            int line,
            std::string message);

    private:
        Logger();

        std::mutex m_Mutex;
        std::vector<std::shared_ptr<ILogSink>> m_Sinks;
    };

    class ConsoleLogSink final : public ILogSink
    {
    public:
        void Serialize(const LogRecord& record) override;
    };
}

#define ANT_LOG(CategoryName, Verbosity, format, ...)                                              \
    do                                                                                             \
    {                                                                                              \
        if (!CategoryName.IsSuppressed(::Ant::Core::LogVerbosity::Verbosity))                      \
        {                                                                                          \
            ::Ant::Core::Logger::Get().Log(                                                        \
                CategoryName,                                                                      \
                ::Ant::Core::LogVerbosity::Verbosity,                                             \
                __FILE__,                                                                          \
                __LINE__,                                                                          \
                ::Ant::Core::FormatMessage(format __VA_OPT__(, ) __VA_ARGS__));                    \
        }                                                                                          \
    } while (false)

#define ANT_CLOG(Condition, CategoryName, Verbosity, format, ...)                                  \
    do                                                                                             \
    {                                                                                              \
        if (Condition)                                                                             \
        {                                                                                          \
            ANT_LOG(CategoryName, Verbosity, format __VA_OPT__(, ) __VA_ARGS__);                   \
        }                                                                                          \
    } while (false)
