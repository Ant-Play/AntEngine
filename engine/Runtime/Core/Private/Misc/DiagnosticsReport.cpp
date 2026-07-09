#include "Misc/DiagnosticsReport.h"

#include "Logging/LogFormatter.h"

#include <fstream>
#include <sstream>

namespace Ant::Core
{
    namespace
    {
        std::string_view ToString(DiagnosticsReportKind kind) noexcept
        {
            switch (kind)
            {
            case DiagnosticsReportKind::Ensure:
                return "Ensure";
            case DiagnosticsReportKind::Fatal:
                return "Fatal";
            }

            return "Unknown";
        }
    }

    std::string FormatDiagnosticsReport(const DiagnosticsReport& report)
    {
        std::ostringstream output;
        output << "Kind: " << ToString(report.m_Kind) << '\n'
               << "Expression: " << report.m_Expression << '\n'
               << "Message: " << report.m_Message << '\n'
               << "Source: " << report.m_Source.GetFile() << ":" << report.m_Source.GetLine()
               << " (" << report.m_Source.GetFunction() << ")\n"
               << "Thread: " << report.m_ThreadIdText << '\n'
               << "Backlog:\n";

        for (const LogRecord& record : report.m_Backlog)
        {
            output << "  " << FormatLogRecord(record) << '\n';
        }

        return output.str();
    }

    bool WriteDiagnosticsReport(
        const DiagnosticsReport& report,
        const std::filesystem::path& path)
    {
        const std::filesystem::path parentPath = path.parent_path();
        if (!parentPath.empty())
        {
            std::error_code error;
            std::filesystem::create_directories(parentPath, error);
            if (error)
            {
                return false;
            }
        }

        std::ofstream output(path, std::ios::out | std::ios::trunc);
        if (!output)
        {
            return false;
        }

        output << FormatDiagnosticsReport(report);
        return static_cast<bool>(output);
    }
}
