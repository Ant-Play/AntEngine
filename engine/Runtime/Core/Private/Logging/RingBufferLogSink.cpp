#include "Logging/Log.h"

namespace Ant::Core
{
    RingBufferLogSink::RingBufferLogSink(std::size_t capacity)
        : m_Capacity(capacity)
    {
    }

    void RingBufferLogSink::Serialize(const LogRecord& record)
    {
        std::scoped_lock lock(m_Mutex);
        if (m_Capacity == 0)
        {
            return;
        }

        if (m_Records.size() == m_Capacity)
        {
            m_Records.erase(m_Records.begin());
        }

        m_Records.push_back(record);
    }

    std::vector<LogRecord> RingBufferLogSink::Snapshot() const
    {
        std::scoped_lock lock(m_Mutex);
        return m_Records;
    }

    Ant::SharedPtr<RingBufferLogSink> MakeRingBufferLogSink(std::size_t capacity)
    {
        return Ant::MakeShared<RingBufferLogSink>(capacity);
    }
}
