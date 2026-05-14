#pragma once

#include <Ant/Core/LogVerbosity.h>

#include <string>

namespace Ant::Core
{
    struct LogRecord
    {
        std::string Category;
        LogVerbosity Verbosity = LogVerbosity::Log;
        std::string Message;
        const char* File = "";
        int Line = 0;
        double TimeSeconds = 0.0;
    };

    class ILogSink
    {
    public:
        virtual ~ILogSink() = default;
        virtual void Serialize(const LogRecord& record) = 0;
    };
}
