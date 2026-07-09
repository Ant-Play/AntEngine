#pragma once

#include "Misc/Build.h"
#include "Misc/Format.h"
#include "Misc/SourceLocation.h"

#include <atomic>
#include <stdexcept>
#include <string>

namespace Ant::Core
{
    struct DiagnosticsReport;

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
        using DiagnosticsReportHandler = void (*)(const DiagnosticsReport& report);

        class NoRecursionScope final
        {
        public:
            NoRecursionScope(int& depth, Ant::SourceLocation location);
            ~NoRecursionScope();

            NoRecursionScope(const NoRecursionScope&) = delete;
            NoRecursionScope& operator=(const NoRecursionScope&) = delete;

        private:
            int& m_Depth;
            bool m_bEntered = false;
        };

        static void SetAssertHandler(AssertHandler handler) noexcept;
        static void SetEnsureHandler(AssertHandler handler) noexcept;
        static void SetDiagnosticsReportHandler(DiagnosticsReportHandler handler) noexcept;
        static DiagnosticsReportHandler GetDiagnosticsReportHandler() noexcept;

        [[noreturn]] static void CheckFailed(
            const char* expression,
            Ant::SourceLocation location,
            std::string message);

        static bool EnsureFailed(
            const char* expression,
            Ant::SourceLocation location,
            std::string message);

        static bool EnsureFailedAlways(
            const char* expression,
            Ant::SourceLocation location,
            std::string message);

    private:
        static AssertHandler GetAssertHandler() noexcept;
        static AssertHandler GetEnsureHandler() noexcept;
    };
}

#define ANT_PRIVATE_JOIN_INNER(a, b) a##b
#define ANT_PRIVATE_JOIN(a, b) ANT_PRIVATE_JOIN_INNER(a, b)

#if ANT_DO_CHECK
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
#else
#define ANT_CHECKF(expression, format, ...)                                                        \
    do                                                                                             \
    {                                                                                              \
        (void)sizeof(expression);                                                                  \
    } while (false)
#endif

#define ANT_CHECK(expression) ANT_CHECKF(expression, "")

#if ANT_DO_CHECK
#define ANT_VERIFYF(expression, format, ...)                                                       \
    ((expression) ? true                                                                           \
                  : (::Ant::Core::Debug::CheckFailed(                                              \
                         #expression,                                                             \
                         ::Ant::SourceLocation::Current(),                                        \
                         ::Ant::Core::FormatCoreMessage(format __VA_OPT__(, ) __VA_ARGS__)),       \
                     false))
#else
#define ANT_VERIFYF(expression, format, ...) (!!(expression))
#endif

#define ANT_VERIFY(expression) ANT_VERIFYF(expression, "")

#if ANT_DO_GUARD_SLOW
#define ANT_CHECK_SLOW(expression) ANT_CHECK(expression)
#define ANT_CHECKF_SLOW(expression, format, ...) ANT_CHECKF(expression, format __VA_OPT__(, ) __VA_ARGS__)
#define ANT_VERIFY_SLOW(expression) ANT_VERIFY(expression)
#define ANT_VERIFYF_SLOW(expression, format, ...) ANT_VERIFYF(expression, format __VA_OPT__(, ) __VA_ARGS__)
#else
#define ANT_CHECK_SLOW(expression)                                                                 \
    do                                                                                             \
    {                                                                                              \
        (void)sizeof(expression);                                                                  \
    } while (false)
#define ANT_CHECKF_SLOW(expression, format, ...)                                                   \
    do                                                                                             \
    {                                                                                              \
        (void)sizeof(expression);                                                                  \
    } while (false)
#define ANT_VERIFY_SLOW(expression) (!!(expression))
#define ANT_VERIFYF_SLOW(expression, format, ...) (!!(expression))
#endif

#if ANT_DO_ENSURE
#define ANT_ENSUREF(expression, format, ...)                                                       \
    ([&]() -> bool                                                                                 \
    {                                                                                              \
        if (expression)                                                                            \
        {                                                                                          \
            return true;                                                                           \
        }                                                                                          \
        static std::atomic_bool s_bAntEnsureReported = false;                                      \
        bool bExpected = false;                                                                    \
        if (s_bAntEnsureReported.compare_exchange_strong(bExpected, true))                         \
        {                                                                                          \
            return ::Ant::Core::Debug::EnsureFailed(                                               \
                #expression,                                                                       \
                ::Ant::SourceLocation::Current(),                                                  \
                ::Ant::Core::FormatCoreMessage(format __VA_OPT__(, ) __VA_ARGS__));                \
        }                                                                                          \
        return false;                                                                              \
    }())

#define ANT_ENSURE_ALWAYSF(expression, format, ...)                                                \
    ((expression) ? true                                                                           \
                  : ::Ant::Core::Debug::EnsureFailedAlways(                                        \
                        #expression,                                                              \
                        ::Ant::SourceLocation::Current(),                                         \
                        ::Ant::Core::FormatCoreMessage(format __VA_OPT__(, ) __VA_ARGS__)))
#else
#define ANT_ENSUREF(expression, format, ...) (!!(expression))
#define ANT_ENSURE_ALWAYSF(expression, format, ...) (!!(expression))
#endif

#define ANT_ENSURE(expression) ANT_ENSUREF(expression, "")
#define ANT_ENSURE_ALWAYS(expression) ANT_ENSURE_ALWAYSF(expression, "")

#define ANT_CHECK_NO_ENTRY() ANT_CHECKF(false, "Code path should never be reached")
#define ANT_UNIMPLEMENTED() ANT_CHECKF(false, "Unimplemented function called")

#if ANT_DO_CHECK
#define ANT_CHECK_NO_REENTRY() ANT_PRIVATE_CHECK_NO_REENTRY(__LINE__)
#define ANT_PRIVATE_CHECK_NO_REENTRY(Line)                                                         \
    do                                                                                             \
    {                                                                                              \
        static std::atomic_bool ANT_PRIVATE_JOIN(s_bAntNoReentry_, Line) = false;                  \
        const bool bWasEntered = ANT_PRIVATE_JOIN(s_bAntNoReentry_, Line).exchange(true);          \
        ANT_CHECKF(!bWasEntered, "Code path reentered");                                          \
    } while (false)

#define ANT_CHECK_NO_RECURSION() ANT_PRIVATE_CHECK_NO_RECURSION(__LINE__)
#define ANT_PRIVATE_CHECK_NO_RECURSION(Line)                                                       \
    thread_local static int ANT_PRIVATE_JOIN(s_AntNoRecursionDepth_, Line) = 0;                    \
    ::Ant::Core::Debug::NoRecursionScope ANT_PRIVATE_JOIN(s_AntNoRecursionScope_, Line)(           \
        ANT_PRIVATE_JOIN(s_AntNoRecursionDepth_, Line),                                            \
        ::Ant::SourceLocation::Current())
#else
#define ANT_CHECK_NO_REENTRY()                                                                     \
    do                                                                                             \
    {                                                                                              \
    } while (false)
#define ANT_CHECK_NO_RECURSION()                                                                   \
    do                                                                                             \
    {                                                                                              \
    } while (false)
#endif
