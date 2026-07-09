#pragma once

#include "Logging/LogField.h"
#include "Logging/Log.h"
#include "Misc/Format.h"

#include <string>
#include <utility>
#include <vector>

namespace Ant::Core
{
    template <typename TValue>
    LogField MakeLogField(std::string name, const TValue& value)
    {
        return LogField{std::move(name), FormatCoreMessage("{}", value)};
    }
}

#define ANT_LOG_FIELD(Name, Value) ::Ant::Core::MakeLogField(Name, Value)
#define ANT_LOG_CONTEXT(Name, Value) ::Ant::Core::MakeLogField(Name, Value)

#if ANT_NO_LOGGING
#define ANT_LOG_STRUCTURED(CategoryName, Verbosity, Message, ...)                                  \
    do                                                                                             \
    {                                                                                              \
    } while (false)
#else
#define ANT_LOG_STRUCTURED(CategoryName, Verbosity, Message, ...)                                  \
    do                                                                                             \
    {                                                                                              \
        if constexpr (::Ant::Core::IsLogVerbosityCompiledIn(                                       \
                          ::Ant::Core::LogVerbosity::Verbosity))                                  \
        {                                                                                          \
            if (!::Ant::Core::LogRegistry::Get().IsSuppressed(                                     \
                    CategoryName,                                                                  \
                    ::Ant::Core::LogVerbosity::Verbosity))                                         \
            {                                                                                      \
                ::Ant::Core::Logger::Get().LogStructured(                                          \
                    CategoryName,                                                                  \
                    ::Ant::Core::LogVerbosity::Verbosity,                                         \
                    ANT_PRIVATE_LOG_SOURCE_LOCATION(),                                             \
                    ::Ant::Core::FormatCoreMessage("{}", Message),                                \
                    ::std::vector<::Ant::Core::LogField>{__VA_ARGS__});                           \
            }                                                                                      \
        }                                                                                          \
    } while (false)
#endif
