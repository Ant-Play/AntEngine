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

    [[nodiscard]] inline std::string FormatLogRecordVerbose(const LogRecord& record)
    {
        std::ostringstream output;
        output << FormatLogRecord(record)
               << " seq=" << record.m_Sequence
               << " thread=" << record.m_ThreadIdText
               << " source=" << record.m_Source.GetFile() << ":" << record.m_Source.GetLine()
               << " function=" << record.m_Source.GetFunction();
        for (const LogField& field : record.m_Fields)
        {
            output << " " << field.m_Name << "=" << field.m_Value;
        }
        return output.str();
    }

    [[nodiscard]] inline std::string EscapeJsonString(std::string_view text)
    {
        std::string escaped;
        for (const char value : text)
        {
            switch (value)
            {
            case '"':
                escaped += "\\\"";
                break;
            case '\\':
                escaped += "\\\\";
                break;
            case '\n':
                escaped += "\\n";
                break;
            case '\r':
                escaped += "\\r";
                break;
            case '\t':
                escaped += "\\t";
                break;
            default:
                escaped += value;
                break;
            }
        }
        return escaped;
    }

    [[nodiscard]] inline std::string FormatLogRecordJsonLine(const LogRecord& record)
    {
        std::ostringstream output;
        output << "{\"sequence\":" << record.m_Sequence
               << ",\"time\":" << record.m_TimeSeconds
               << ",\"thread\":\"" << EscapeJsonString(record.m_ThreadIdText)
               << "\",\"category\":\"" << EscapeJsonString(record.m_Category.ToString())
               << "\",\"verbosity\":\"" << ToString(record.m_Verbosity)
               << "\",\"message\":\"" << EscapeJsonString(record.m_Message)
               << "\",\"source\":{\"file\":\"" << EscapeJsonString(record.m_Source.GetFile())
               << "\",\"line\":" << record.m_Source.GetLine()
               << ",\"function\":\"" << EscapeJsonString(record.m_Source.GetFunction())
               << "\"},\"fields\":{";

        bool bFirstField = true;
        for (const LogField& field : record.m_Fields)
        {
            if (!bFirstField)
            {
                output << ",";
            }
            bFirstField = false;
            output << "\"" << EscapeJsonString(field.m_Name) << "\":\""
                   << EscapeJsonString(field.m_Value) << "\"";
        }

        output << "}}";
        return output.str();
    }
}
