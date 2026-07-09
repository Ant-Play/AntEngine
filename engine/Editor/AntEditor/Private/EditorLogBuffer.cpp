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
            ++m_DroppedRecordCount;
            return;
        }

        if (m_Records.size() == m_Capacity)
        {
            m_Records.erase(m_Records.begin());
            ++m_DroppedRecordCount;
        }

        m_Records.push_back(EditorLogRecord{
            .m_Sequence = record.m_Sequence,
            .m_Category = std::string(record.m_Category.ToString()),
            .m_Verbosity = record.m_Verbosity,
            .m_Message = record.m_Message,
            .m_File = record.m_Source.GetFile(),
            .m_Line = static_cast<int>(record.m_Source.GetLine()),
            .m_ThreadIdText = record.m_ThreadIdText,
            .m_Function = record.m_Source.GetFunction(),
            .m_Fields = record.m_Fields,
            .m_TimeSeconds = record.m_TimeSeconds,
        });
    }

    void EditorLogBuffer::Clear()
    {
        std::lock_guard lock(m_Mutex);
        m_Records.clear();
        m_DroppedRecordCount = 0;
    }

    std::size_t EditorLogBuffer::GetDroppedRecordCount() const
    {
        std::lock_guard lock(m_Mutex);
        return m_DroppedRecordCount;
    }

    std::size_t EditorLogBuffer::GetRecordCount() const
    {
        std::lock_guard lock(m_Mutex);
        return m_Records.size();
    }

    std::vector<EditorLogRecord> EditorLogBuffer::GetRecords() const
    {
        std::lock_guard lock(m_Mutex);
        return m_Records;
    }

    std::vector<std::string> EditorLogBuffer::GetCategories() const
    {
        std::lock_guard lock(m_Mutex);
        std::vector<std::string> categories;
        categories.reserve(m_Records.size());
        for (const EditorLogRecord& record : m_Records)
        {
            if (std::find(categories.begin(), categories.end(), record.m_Category) ==
                categories.end())
            {
                categories.push_back(record.m_Category);
            }
        }

        std::sort(categories.begin(), categories.end());
        return categories;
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
        if (IsCategoryDisabled(record, filter))
        {
            return false;
        }

        if (!filter.m_TextSubstring.empty() &&
            record.m_Message.find(filter.m_TextSubstring) == std::string::npos)
        {
            return false;
        }

        if (!filter.m_FieldSubstring.empty())
        {
            const auto fieldMatches = [&filter](const Ant::Core::LogField& field)
            {
                return field.m_Name.find(filter.m_FieldSubstring) != std::string::npos ||
                    field.m_Value.find(filter.m_FieldSubstring) != std::string::npos;
            };
            if (std::none_of(record.m_Fields.begin(), record.m_Fields.end(), fieldMatches))
            {
                return false;
            }
        }

        return IsVerbosityEnabled(record.m_Verbosity, filter);
    }

    bool EditorLogBuffer::IsCategoryDisabled(
        const EditorLogRecord& record,
        const EditorLogFilter& filter)
    {
        return std::find(
            filter.m_DisabledCategories.begin(),
            filter.m_DisabledCategories.end(),
            record.m_Category) != filter.m_DisabledCategories.end();
    }

    bool EditorLogBuffer::IsVerbosityEnabled(
        Ant::Core::LogVerbosity verbosity,
        const EditorLogFilter& filter)
    {
        switch (verbosity)
        {
        case Ant::Core::LogVerbosity::Fatal:
        case Ant::Core::LogVerbosity::Error:
            return filter.m_bShowErrors;
        case Ant::Core::LogVerbosity::Warning:
            return filter.m_bShowWarnings;
        case Ant::Core::LogVerbosity::Display:
        case Ant::Core::LogVerbosity::Log:
            return filter.m_bShowMessages;
        case Ant::Core::LogVerbosity::Verbose:
        case Ant::Core::LogVerbosity::VeryVerbose:
            return filter.m_bShowVerbose;
        default:
            return true;
        }
    }
}
