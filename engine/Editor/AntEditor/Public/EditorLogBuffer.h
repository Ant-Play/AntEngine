#pragma once

#include "Logging/LogSink.h"

#include <cstddef>
#include <mutex>
#include <string>
#include <vector>

namespace Ant::Editor
{
    struct EditorLogRecord
    {
        std::string m_Category;
        Ant::Core::LogVerbosity m_Verbosity = Ant::Core::LogVerbosity::Log;
        std::string m_Message;
        std::string m_File;
        int m_Line = 0;
        double m_TimeSeconds = 0.0;
    };

    struct EditorLogFilter
    {
        std::string m_CategorySubstring;
        std::string m_TextSubstring;
        Ant::Core::LogVerbosity m_MaxVerbosity = Ant::Core::LogVerbosity::VeryVerbose;
    };

    class EditorLogBuffer final : public Ant::Core::ILogSink
    {
    public:
        explicit EditorLogBuffer(std::size_t capacity = 512);

        void Serialize(const Ant::Core::LogRecord& record) override;
        void Clear();
        [[nodiscard]] std::vector<EditorLogRecord> GetRecords() const;
        [[nodiscard]] std::vector<EditorLogRecord> GetFilteredRecords(const EditorLogFilter& filter) const;

    private:
        [[nodiscard]] static bool MatchesFilter(const EditorLogRecord& record, const EditorLogFilter& filter);

        mutable std::mutex m_Mutex;
        std::vector<EditorLogRecord> m_Records;
        std::size_t m_Capacity = 512;
    };
}
