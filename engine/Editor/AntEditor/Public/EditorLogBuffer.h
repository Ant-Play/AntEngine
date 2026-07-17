#pragma once

#include "Logging/LogField.h"
#include "Logging/LogSink.h"
#include "Templates/SharedPtr.h"

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace Ant::Editor
{
    struct EditorLogRecordCopyMoveCounts
    {
        std::size_t m_CopyCount = 0;
        std::size_t m_MoveCount = 0;
    };

    struct EditorLogRecord
    {
        EditorLogRecord() = default;
        explicit EditorLogRecord(const Ant::Core::LogRecord& record);
        EditorLogRecord(const EditorLogRecord& other);
        EditorLogRecord(EditorLogRecord&& other) noexcept;
        EditorLogRecord& operator=(const EditorLogRecord& other);
        EditorLogRecord& operator=(EditorLogRecord&& other) noexcept;

        static void ResetCopyMoveCountsForTesting() noexcept;
        [[nodiscard]] static EditorLogRecordCopyMoveCounts CaptureCopyMoveCountsForTesting() noexcept;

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

        [[nodiscard]] bool operator==(const EditorLogFilter& other) const = default;
    };

    struct EditorLogSnapshot
    {
        std::uint64_t m_DataRevision = 0;
        std::uint64_t m_FilterRevision = 0;
        std::vector<Ant::SharedPtr<const EditorLogRecord>> m_VisibleRecords;
        std::vector<std::string> m_Categories;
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
        [[nodiscard]] Ant::SharedPtr<const EditorLogSnapshot> BuildSnapshot(
            const EditorLogFilter& filter,
            std::uint64_t filterRevision) const;
        [[nodiscard]] std::size_t GetSnapshotBuildCountForTesting() const;
        void InjectCategoryAllocationFailureForTesting();

    private:
        [[nodiscard]] static bool MatchesFilter(const EditorLogRecord& record, const EditorLogFilter& filter);
        [[nodiscard]] static bool IsCategoryDisabled(const EditorLogRecord& record, const EditorLogFilter& filter);
        [[nodiscard]] static bool IsVerbosityEnabled(Ant::Core::LogVerbosity verbosity, const EditorLogFilter& filter);
        static void AdvanceRevision(std::uint64_t& revision) noexcept;
        void AddCategoryLocked(const std::string& category);
        void RemoveCategoryLocked(const std::string& category);

        mutable std::mutex m_Mutex;
        std::vector<Ant::SharedPtr<const EditorLogRecord>> m_RecordSlots;
        std::unordered_map<std::string, std::size_t> m_CategoryCounts;
        std::size_t m_Capacity = DefaultCapacity;
        std::size_t m_HeadIndex = 0;
        std::size_t m_RecordCount = 0;
        std::size_t m_DroppedRecordCount = 0;
        std::uint64_t m_DataRevision = 0;
        mutable Ant::SharedPtr<const EditorLogSnapshot> m_CachedSnapshot;
        mutable std::size_t m_SnapshotBuildCount = 0;
        bool m_bFailNextCategoryAllocationForTesting = false;
    };
}
