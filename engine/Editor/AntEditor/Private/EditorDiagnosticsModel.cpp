#include "EditorDiagnosticsModel.h"

#include <algorithm>
#include <iterator>

namespace Ant::Editor
{
    EditorDiagnosticsModel::EditorDiagnosticsModel(std::size_t capacity)
        : m_Capacity(capacity)
    {
    }

    void EditorDiagnosticsModel::AddReport(const Ant::Core::DiagnosticsReport& report)
    {
        std::lock_guard lock(m_Mutex);
        if (m_Capacity == 0)
        {
            ++m_DroppedReportCount;
            return;
        }

        if (m_Reports.size() == m_Capacity)
        {
            m_Reports.erase(m_Reports.begin());
            ++m_DroppedReportCount;
        }

        m_Reports.push_back(report);
    }

    void EditorDiagnosticsModel::Clear()
    {
        std::lock_guard lock(m_Mutex);
        m_Reports.clear();
        m_DroppedReportCount = 0;
    }

    std::size_t EditorDiagnosticsModel::GetDroppedReportCount() const
    {
        std::lock_guard lock(m_Mutex);
        return m_DroppedReportCount;
    }

    std::vector<Ant::Core::DiagnosticsReport> EditorDiagnosticsModel::GetReports() const
    {
        std::lock_guard lock(m_Mutex);
        return m_Reports;
    }

    std::vector<Ant::Core::DiagnosticsReport> EditorDiagnosticsModel::GetReports(
        Ant::Core::DiagnosticsReportKind kind) const
    {
        std::lock_guard lock(m_Mutex);
        std::vector<Ant::Core::DiagnosticsReport> reports;
        std::copy_if(
            m_Reports.begin(),
            m_Reports.end(),
            std::back_inserter(reports),
            [kind](const Ant::Core::DiagnosticsReport& report)
            {
                return report.m_Kind == kind;
            });
        return reports;
    }

    std::vector<EditorEnsureSummary> EditorDiagnosticsModel::GetEnsureSummaries() const
    {
        std::lock_guard lock(m_Mutex);
        std::vector<EditorEnsureSummary> summaries;

        for (const Ant::Core::DiagnosticsReport& report : m_Reports)
        {
            if (report.m_Kind != Ant::Core::DiagnosticsReportKind::Ensure)
            {
                continue;
            }

            const std::string file = report.m_Source.GetFile();
            auto existing = std::find_if(
                summaries.begin(),
                summaries.end(),
                [&report, &file](const EditorEnsureSummary& summary)
                {
                    return summary.m_Expression == report.m_Expression &&
                        summary.m_File == file &&
                        summary.m_Line == report.m_Source.GetLine();
                });

            if (existing != summaries.end())
            {
                ++existing->m_HitCount;
                existing->m_Message = report.m_Message;
                continue;
            }

            summaries.push_back(EditorEnsureSummary{
                .m_Expression = report.m_Expression,
                .m_Message = report.m_Message,
                .m_File = file,
                .m_Line = report.m_Source.GetLine(),
                .m_HitCount = 1,
            });
        }

        return summaries;
    }
}
