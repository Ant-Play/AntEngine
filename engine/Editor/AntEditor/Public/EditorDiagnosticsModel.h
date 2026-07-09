#pragma once

#include "Misc/DiagnosticsReport.h"

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace Ant::Editor
{
    struct EditorEnsureSummary
    {
        std::string m_Expression;
        std::string m_Message;
        std::string m_File;
        std::uint_least32_t m_Line = 0;
        std::size_t m_HitCount = 0;
    };

    class EditorDiagnosticsModel final
    {
    public:
        static constexpr std::size_t DefaultCapacity = 256;

        explicit EditorDiagnosticsModel(std::size_t capacity = DefaultCapacity);

        void AddReport(const Ant::Core::DiagnosticsReport& report);
        void Clear();
        [[nodiscard]] std::size_t GetCapacity() const noexcept { return m_Capacity; }
        [[nodiscard]] std::size_t GetDroppedReportCount() const;
        [[nodiscard]] std::vector<Ant::Core::DiagnosticsReport> GetReports() const;
        [[nodiscard]] std::vector<Ant::Core::DiagnosticsReport> GetReports(
            Ant::Core::DiagnosticsReportKind kind) const;
        [[nodiscard]] std::vector<EditorEnsureSummary> GetEnsureSummaries() const;

    private:
        mutable std::mutex m_Mutex;
        std::vector<Ant::Core::DiagnosticsReport> m_Reports;
        std::size_t m_Capacity = DefaultCapacity;
        std::size_t m_DroppedReportCount = 0;
    };
}
