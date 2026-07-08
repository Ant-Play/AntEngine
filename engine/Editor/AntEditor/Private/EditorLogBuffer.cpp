#include "EditorLogBuffer.h"

#include <algorithm>
#include <iterator>

namespace Ant::Editor
{
    EditorLogBuffer::EditorLogBuffer(std::size_t capacity)
        : m_Capacity(capacity)
    {
    }

    void EditorLogBuffer::Serialize(const Ant::Core::LogRecord& record)
    {
        std::lock_guard lock(m_Mutex);
        if (m_Capacity == 0)
        {
            return;
        }

        if (m_Records.size() == m_Capacity)
        {
            m_Records.erase(m_Records.begin());
        }

        m_Records.push_back(EditorLogRecord{
            .m_Category = std::string(record.m_Category.ToString()),
            .m_Verbosity = record.m_Verbosity,
            .m_Message = record.m_Message,
            .m_File = record.m_Source.GetFile(),
            .m_Line = static_cast<int>(record.m_Source.GetLine()),
            .m_TimeSeconds = record.m_TimeSeconds,
        });
    }

    void EditorLogBuffer::Clear()
    {
        std::lock_guard lock(m_Mutex);
        m_Records.clear();
    }

    std::vector<EditorLogRecord> EditorLogBuffer::GetRecords() const
    {
        std::lock_guard lock(m_Mutex);
        return m_Records;
    }

    std::vector<EditorLogRecord> EditorLogBuffer::GetFilteredRecords(const EditorLogFilter& filter) const
    {
        std::lock_guard lock(m_Mutex);
        std::vector<EditorLogRecord> filtered;
        std::copy_if(
            m_Records.begin(),
            m_Records.end(),
            std::back_inserter(filtered),
            [&filter](const EditorLogRecord& record)
            {
                return MatchesFilter(record, filter);
            });
        return filtered;
    }

    bool EditorLogBuffer::MatchesFilter(const EditorLogRecord& record, const EditorLogFilter& filter)
    {
        if (!filter.m_CategorySubstring.empty() &&
            record.m_Category.find(filter.m_CategorySubstring) == std::string::npos)
        {
            return false;
        }

        if (!filter.m_TextSubstring.empty() &&
            record.m_Message.find(filter.m_TextSubstring) == std::string::npos)
        {
            return false;
        }

        return static_cast<unsigned char>(record.m_Verbosity) <=
            static_cast<unsigned char>(filter.m_MaxVerbosity);
    }
}
