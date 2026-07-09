#pragma once

#include "Logging/LogField.h"
#include "Logging/LogSink.h"

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace Ant::Editor
{
    struct EditorLogRecord
    {
        std::uint64_t m_Sequence = 0;
        std::string m_Category;
        Ant::Core::LogVerbosity m_Verbosity = Ant::Core::LogVerbosity::Log;
        std::string m_Message;
        std::string m_File;
        int m_Line = 0;
        std::string m_ThreadIdText;
        std::string m_Function;
        std::vector<Ant::Core::LogField> m_Fields;
        double m_TimeSeconds = 0.0;
    };

    struct EditorLogFilter
    {
        std::string m_TextSubstring;
        std::string m_FieldSubstring;
        std::vector<std::string> m_DisabledCategories;
        bool m_bShowErrors = true;
        bool m_bShowWarnings = true;
        bool m_bShowMessages = true;
        bool m_bShowVerbose = true;
    };

    class EditorLogBuffer final : public Ant::Core::ILogSink
    {
    public:
        static constexpr std::size_t DefaultCapacity = 10000;

        explicit EditorLogBuffer(std::size_t capacity = DefaultCapacity);

        void Serialize(const Ant::Core::LogRecord& record) override;
        [[nodiscard]] bool SupportsStructuredRecord() const noexcept override { return true; }
        void Clear();
        [[nodiscard]] std::size_t GetCapacity() const noexcept { return m_Capacity; }
        [[nodiscard]] std::size_t GetDroppedRecordCount() const;
        [[nodiscard]] std::size_t GetRecordCount() const;
        [[nodiscard]] std::vector<EditorLogRecord> GetRecords() const;
        [[nodiscard]] std::vector<std::string> GetCategories() const;
        [[nodiscard]] std::vector<EditorLogRecord> GetFilteredRecords(const EditorLogFilter& filter) const;

    private:
        [[nodiscard]] static bool MatchesFilter(const EditorLogRecord& record, const EditorLogFilter& filter);
        [[nodiscard]] static bool IsCategoryDisabled(const EditorLogRecord& record, const EditorLogFilter& filter);
        [[nodiscard]] static bool IsVerbosityEnabled(Ant::Core::LogVerbosity verbosity, const EditorLogFilter& filter);

        mutable std::mutex m_Mutex;
        std::vector<EditorLogRecord> m_Records;
        std::size_t m_Capacity = DefaultCapacity;
        std::size_t m_DroppedRecordCount = 0;
    };
}
