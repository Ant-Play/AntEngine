#pragma once

#include "Logging/LogRecord.h"

namespace Ant::Core
{
    class ILogSink
    {
    public:
        virtual ~ILogSink() = default;
        virtual void Serialize(const LogRecord& record) = 0;
        virtual void Flush() {}
        [[nodiscard]] virtual bool CanUseDuringFatal() const noexcept { return true; }
        [[nodiscard]] virtual bool RequiresMainThread() const noexcept { return false; }
        [[nodiscard]] virtual bool SupportsStructuredRecord() const noexcept { return false; }
    };
}
