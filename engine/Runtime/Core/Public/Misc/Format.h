#pragma once

#include <format>
#include <string>
#include <string_view>
#include <utility>

#if defined(FormatMessage)
#undef FormatMessage
#endif

namespace Ant::Core
{
    inline std::string FormatCoreMessage(std::string_view message)
    {
        return std::string(message);
    }

    template <typename... TArgs>
    std::string FormatCoreMessage(std::format_string<TArgs...> format, TArgs&&... args)
    {
        return std::format(format, std::forward<TArgs>(args)...);
    }
}
