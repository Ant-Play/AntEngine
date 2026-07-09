#pragma once

#include "Logging/LogRecord.h"

#include <cstddef>
#include <mutex>
#include <vector>

namespace Ant::Core
{
    class AsyncLogQueue final
    {
    public:
        void Enqueue(LogRecord record);
        std::vector<LogRecord> Drain();
        [[nodiscard]] std::size_t GetPendingCount() const;

    private:
        mutable std::mutex m_Mutex;
        std::vector<LogRecord> m_Records;
    };
}
