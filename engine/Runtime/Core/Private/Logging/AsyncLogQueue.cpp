#include "Logging/AsyncLogQueue.h"

#include <utility>

namespace Ant::Core
{
    void AsyncLogQueue::Enqueue(LogRecord record)
    {
        std::scoped_lock lock(m_Mutex);
        m_Records.push_back(std::move(record));
    }

    std::vector<LogRecord> AsyncLogQueue::Drain()
    {
        std::scoped_lock lock(m_Mutex);
        std::vector<LogRecord> records;
        records.swap(m_Records);
        return records;
    }

    std::size_t AsyncLogQueue::GetPendingCount() const
    {
        std::scoped_lock lock(m_Mutex);
        return m_Records.size();
    }
}
