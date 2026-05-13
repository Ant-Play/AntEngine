#include <Ant/Core/Version.h>

namespace Ant::Core
{
    std::string_view GetEngineName() noexcept
    {
        return "AntEngine";
    }

    std::string_view GetEngineVersion() noexcept
    {
        return "0.1.0";
    }
}
