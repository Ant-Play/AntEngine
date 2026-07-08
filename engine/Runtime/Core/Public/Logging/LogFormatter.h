#pragma once

#include "Logging/LogRecord.h"

#include <sstream>
#include <string>
#include <string_view>

namespace Ant::Core
{
    [[nodiscard]] inline std::string_view ToString(LogVerbosity verbosity) noexcept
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

    [[nodiscard]] inline std::string FormatLogRecord(const LogRecord& record)
    {
        std::ostringstream output;
        output << "[" << ToString(record.m_Verbosity) << "][" << record.m_Category.ToString()
               << "] " << record.m_Message;
        return output.str();
    }
}
