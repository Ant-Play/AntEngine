#include "EditorLogBuffer.h"

#include <algorithm>
#include <atomic>
#include <new>
#include <utility>

namespace Ant::Editor
{
    namespace
    {
        std::atomic_size_t g_EditorLogRecordCopyCount = 0;
        std::atomic_size_t g_EditorLogRecordMoveCount = 0;
    }

    EditorLogRecord::EditorLogRecord(const Ant::Core::LogRecord& record)
        : m_Sequence(record.m_Sequence)
        , m_Category(record.m_Category.ToString())
        , m_Verbosity(record.m_Verbosity)
        , m_Message(record.m_Message)
        , m_File(record.m_Source.GetFile())
        , m_Line(static_cast<int>(record.m_Source.GetLine()))
        , m_ThreadIdText(record.m_ThreadIdText)
        , m_Function(record.m_Source.GetFunction())
        , m_Fields(record.m_Fields)
        , m_TimeSeconds(record.m_TimeSeconds)
    {
    }

    EditorLogRecord::EditorLogRecord(const EditorLogRecord& other)
        : m_Sequence(other.m_Sequence)
        , m_Category(other.m_Category)
        , m_Verbosity(other.m_Verbosity)
        , m_Message(other.m_Message)
        , m_File(other.m_File)
        , m_Line(other.m_Line)
        , m_ThreadIdText(other.m_ThreadIdText)
        , m_Function(other.m_Function)
        , m_Fields(other.m_Fields)
        , m_TimeSeconds(other.m_TimeSeconds)
    {
        g_EditorLogRecordCopyCount.fetch_add(1, std::memory_order_relaxed);
    }

    EditorLogRecord::EditorLogRecord(EditorLogRecord&& other) noexcept
        : m_Sequence(other.m_Sequence)
        , m_Category(std::move(other.m_Category))
        , m_Verbosity(other.m_Verbosity)
        , m_Message(std::move(other.m_Message))
        , m_File(std::move(other.m_File))
        , m_Line(other.m_Line)
        , m_ThreadIdText(std::move(other.m_ThreadIdText))
        , m_Function(std::move(other.m_Function))
        , m_Fields(std::move(other.m_Fields))
        , m_TimeSeconds(other.m_TimeSeconds)
    {
        g_EditorLogRecordMoveCount.fetch_add(1, std::memory_order_relaxed);
    }

    EditorLogRecord& EditorLogRecord::operator=(const EditorLogRecord& other)
    {
        if (this == &other)
        {
            return *this;
        }

        m_Sequence = other.m_Sequence;
        m_Category = other.m_Category;
        m_Verbosity = other.m_Verbosity;
        m_Message = other.m_Message;
        m_File = other.m_File;
        m_Line = other.m_Line;
        m_ThreadIdText = other.m_ThreadIdText;
        m_Function = other.m_Function;
        m_Fields = other.m_Fields;
        m_TimeSeconds = other.m_TimeSeconds;
        g_EditorLogRecordCopyCount.fetch_add(1, std::memory_order_relaxed);
        return *this;
    }

    EditorLogRecord& EditorLogRecord::operator=(EditorLogRecord&& other) noexcept
    {
        if (this == &other)
        {
            return *this;
        }

        m_Sequence = other.m_Sequence;
        m_Category = std::move(other.m_Category);
        m_Verbosity = other.m_Verbosity;
        m_Message = std::move(other.m_Message);
        m_File = std::move(other.m_File);
        m_Line = other.m_Line;
        m_ThreadIdText = std::move(other.m_ThreadIdText);
        m_Function = std::move(other.m_Function);
        m_Fields = std::move(other.m_Fields);
        m_TimeSeconds = other.m_TimeSeconds;
        g_EditorLogRecordMoveCount.fetch_add(1, std::memory_order_relaxed);
        return *this;
    }

    void EditorLogRecord::ResetCopyMoveCountsForTesting() noexcept
    {
        g_EditorLogRecordCopyCount.store(0, std::memory_order_relaxed);
        g_EditorLogRecordMoveCount.store(0, std::memory_order_relaxed);
    }

    EditorLogRecordCopyMoveCounts EditorLogRecord::CaptureCopyMoveCountsForTesting() noexcept
    {
        return EditorLogRecordCopyMoveCounts{
            .m_CopyCount = g_EditorLogRecordCopyCount.load(std::memory_order_relaxed),
            .m_MoveCount = g_EditorLogRecordMoveCount.load(std::memory_order_relaxed),
        };
    }

    EditorLogBuffer::EditorLogBuffer(std::size_t capacity)
        : m_RecordSlots(capacity)
        , m_Capacity(capacity)
    {
    }

    void EditorLogBuffer::Serialize(const Ant::Core::LogRecord& record)
    {
        if (m_Capacity == 0)
        {
            std::lock_guard lock(m_Mutex);
            ++m_DroppedRecordCount;
            return;
        }

        Ant::SharedPtr<const EditorLogRecord> immutableRecord =
            Ant::MakeShared<EditorLogRecord>(record);

        std::lock_guard lock(m_Mutex);
        AddCategoryLocked(immutableRecord->m_Category);
        std::size_t writeIndex = 0;
        if (m_RecordCount == m_Capacity)
        {
            writeIndex = m_HeadIndex;
            RemoveCategoryLocked(m_RecordSlots[writeIndex]->m_Category);
            m_HeadIndex = (m_HeadIndex + 1) % m_Capacity;
            ++m_DroppedRecordCount;
        }
        else
        {
            writeIndex = (m_HeadIndex + m_RecordCount) % m_Capacity;
            ++m_RecordCount;
        }

        m_RecordSlots[writeIndex] = std::move(immutableRecord);
        AdvanceRevision(m_DataRevision);
    }

    void EditorLogBuffer::Clear()
    {
        std::lock_guard lock(m_Mutex);
        const bool bHadRecords = m_RecordCount != 0;
        for (Ant::SharedPtr<const EditorLogRecord>& slot : m_RecordSlots)
        {
            slot.Reset();
        }
        m_CategoryCounts.clear();
        m_HeadIndex = 0;
        m_RecordCount = 0;
        m_DroppedRecordCount = 0;
        m_bFailNextCategoryAllocationForTesting = false;
        if (bHadRecords)
        {
            AdvanceRevision(m_DataRevision);
            m_CachedSnapshot.Reset();
        }
    }

    std::size_t EditorLogBuffer::GetDroppedRecordCount() const
    {
        std::lock_guard lock(m_Mutex);
        return m_DroppedRecordCount;
    }

    std::size_t EditorLogBuffer::GetRecordCount() const
    {
        std::lock_guard lock(m_Mutex);
        return m_RecordCount;
    }

    std::vector<EditorLogRecord> EditorLogBuffer::GetRecords() const
    {
        std::lock_guard lock(m_Mutex);
        std::vector<EditorLogRecord> records;
        records.reserve(m_RecordCount);
        for (std::size_t offset = 0; offset < m_RecordCount; ++offset)
        {
            const std::size_t index = (m_HeadIndex + offset) % m_Capacity;
            records.push_back(*m_RecordSlots[index]);
        }
        return records;
    }

    std::vector<std::string> EditorLogBuffer::GetCategories() const
    {
        std::lock_guard lock(m_Mutex);
        std::vector<std::string> categories;
        categories.reserve(m_CategoryCounts.size());
        for (const auto& [category, count] : m_CategoryCounts)
        {
            (void)count;
            categories.push_back(category);
        }
        std::sort(categories.begin(), categories.end());
        return categories;
    }

    std::vector<EditorLogRecord> EditorLogBuffer::GetFilteredRecords(
        const EditorLogFilter& filter) const
    {
        std::lock_guard lock(m_Mutex);
        std::vector<EditorLogRecord> filtered;
        filtered.reserve(m_RecordCount);
        for (std::size_t offset = 0; offset < m_RecordCount; ++offset)
        {
            const std::size_t index = (m_HeadIndex + offset) % m_Capacity;
            const EditorLogRecord& record = *m_RecordSlots[index];
            if (MatchesFilter(record, filter))
            {
                filtered.push_back(record);
            }
        }
        return filtered;
    }

    Ant::SharedPtr<const EditorLogSnapshot> EditorLogBuffer::BuildSnapshot(
        const EditorLogFilter& filter,
        std::uint64_t filterRevision) const
    {
        std::lock_guard lock(m_Mutex);
        if (m_CachedSnapshot &&
            m_CachedSnapshot->m_DataRevision == m_DataRevision &&
            m_CachedSnapshot->m_FilterRevision == filterRevision)
        {
            return m_CachedSnapshot;
        }

        Ant::SharedPtr<EditorLogSnapshot> snapshot = Ant::MakeShared<EditorLogSnapshot>();
        snapshot->m_DataRevision = m_DataRevision;
        snapshot->m_FilterRevision = filterRevision;
        snapshot->m_Categories.reserve(m_CategoryCounts.size());
        for (const auto& [category, count] : m_CategoryCounts)
        {
            (void)count;
            snapshot->m_Categories.push_back(category);
        }
        std::sort(snapshot->m_Categories.begin(), snapshot->m_Categories.end());

        snapshot->m_VisibleRecords.reserve(m_RecordCount);
        for (std::size_t offset = 0; offset < m_RecordCount; ++offset)
        {
            const std::size_t index = (m_HeadIndex + offset) % m_Capacity;
            const Ant::SharedPtr<const EditorLogRecord>& record = m_RecordSlots[index];
            if (MatchesFilter(*record, filter))
            {
                snapshot->m_VisibleRecords.push_back(record);
            }
        }

        Ant::SharedPtr<const EditorLogSnapshot> immutableSnapshot = snapshot;
        m_CachedSnapshot = std::move(immutableSnapshot);
        ++m_SnapshotBuildCount;
        return m_CachedSnapshot;
    }

    std::size_t EditorLogBuffer::GetSnapshotBuildCountForTesting() const
    {
        std::lock_guard lock(m_Mutex);
        return m_SnapshotBuildCount;
    }

    void EditorLogBuffer::InjectCategoryAllocationFailureForTesting()
    {
        std::lock_guard lock(m_Mutex);
        m_bFailNextCategoryAllocationForTesting = true;
    }

    bool EditorLogBuffer::MatchesFilter(
        const EditorLogRecord& record,
        const EditorLogFilter& filter)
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

    void EditorLogBuffer::AdvanceRevision(std::uint64_t& revision) noexcept
    {
        ++revision;
        if (revision == 0)
        {
            ++revision;
        }
    }

    void EditorLogBuffer::AddCategoryLocked(const std::string& category)
    {
        const auto found = m_CategoryCounts.find(category);
        if (found != m_CategoryCounts.end())
        {
            ++found->second;
            return;
        }

        if (m_bFailNextCategoryAllocationForTesting)
        {
            m_bFailNextCategoryAllocationForTesting = false;
            throw std::bad_alloc();
        }

        m_CategoryCounts.emplace(category, 1);
    }

    void EditorLogBuffer::RemoveCategoryLocked(const std::string& category)
    {
        const auto found = m_CategoryCounts.find(category);
        if (found == m_CategoryCounts.end())
        {
            return;
        }

        if (--found->second == 0)
        {
            m_CategoryCounts.erase(found);
        }
    }
}
