#pragma once

#include "Logging/LogRecord.h"
#include "Misc/SourceLocation.h"

#include <filesystem>
#include <string>
#include <vector>

namespace Ant::Core
{
    enum class DiagnosticsReportKind
    {
        Ensure,
        Fatal,
    };

    struct DiagnosticsReport
    {
        DiagnosticsReportKind m_Kind = DiagnosticsReportKind::Ensure;
        std::string m_Expression;
        std::string m_Message;
        Ant::SourceLocation m_Source;
        std::string m_ThreadIdText;
        std::vector<LogRecord> m_Backlog;
    };

    [[nodiscard]] std::string FormatDiagnosticsReport(const DiagnosticsReport& report);
    [[nodiscard]] bool WriteDiagnosticsReport(
        const DiagnosticsReport& report,
        const std::filesystem::path& path);
}
