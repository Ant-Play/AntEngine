#pragma once

#include "Misc/SourceLocation.h"

#include <format>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#if defined(FormatMessage)
#undef FormatMessage
#endif

namespace Ant::Core
{
    struct AssertContext
    {
        const char* Expression = "";
        Ant::SourceLocation Location;
        std::string Message;
    };

    class AssertionException final : public std::runtime_error
    {
    public:
        explicit AssertionException(const std::string& message)
            : std::runtime_error(message)
        {
        }
    };

    class Debug
    {
    public:
        using AssertHandler = void (*)(const AssertContext& context);

        static void SetAssertHandler(AssertHandler handler) noexcept;
        static void SetEnsureHandler(AssertHandler handler) noexcept;

        [[noreturn]] static void CheckFailed(
            const char* expression,
            Ant::SourceLocation location,
            std::string message);

        static bool EnsureFailed(
            const char* expression,
            Ant::SourceLocation location,
            std::string message);

    private:
        static AssertHandler GetAssertHandler() noexcept;
        static AssertHandler GetEnsureHandler() noexcept;
    };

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

#define ANT_CHECKF(expression, format, ...)                                                        \
    do                                                                                             \
    {                                                                                              \
        if (!(expression))                                                                         \
        {                                                                                          \
            ::Ant::Core::Debug::CheckFailed(                                                       \
                #expression,                                                                       \
                ::Ant::SourceLocation::Current(),                                                  \
                ::Ant::Core::FormatCoreMessage(format __VA_OPT__(, ) __VA_ARGS__));                \
        }                                                                                          \
    } while (false)

#define ANT_CHECK(expression) ANT_CHECKF(expression, "")

#define ANT_VERIFYF(expression, format, ...)                                                       \
    ((expression) ? true                                                                           \
                  : (::Ant::Core::Debug::CheckFailed(                                              \
                         #expression,                                                             \
                         ::Ant::SourceLocation::Current(),                                        \
                         ::Ant::Core::FormatCoreMessage(format __VA_OPT__(, ) __VA_ARGS__)),       \
                     false))

#define ANT_VERIFY(expression) ANT_VERIFYF(expression, "")

#define ANT_ENSUREF(expression, format, ...)                                                       \
    ((expression) ? true                                                                           \
                  : ::Ant::Core::Debug::EnsureFailed(                                              \
                        #expression,                                                              \
                        ::Ant::SourceLocation::Current(),                                         \
                        ::Ant::Core::FormatCoreMessage(format __VA_OPT__(, ) __VA_ARGS__)))

#define ANT_ENSURE(expression) ANT_ENSUREF(expression, "")
