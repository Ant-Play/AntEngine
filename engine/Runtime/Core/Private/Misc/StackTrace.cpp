#include "Misc/StackTrace.h"

namespace Ant::Core
{
    std::string CaptureStackTraceText(std::uint32_t framesToSkip)
    {
        (void)framesToSkip;
        return "Stack trace capture is not available on this platform.";
    }
}
