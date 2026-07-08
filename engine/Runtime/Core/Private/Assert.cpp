#include "Misc/Assert.h"

#include <cstdlib>
#include <iostream>
#include <utility>

namespace Ant::Core
{
    namespace
    {
        Debug::AssertHandler g_AssertHandler = nullptr;
        Debug::AssertHandler g_EnsureHandler = nullptr;
    }

    void Debug::SetAssertHandler(AssertHandler handler) noexcept
    {
        g_AssertHandler = handler;
    }

    void Debug::SetEnsureHandler(AssertHandler handler) noexcept
    {
        g_EnsureHandler = handler;
    }

    [[noreturn]] void Debug::CheckFailed(
        const char* expression,
        Ant::SourceLocation location,
        std::string message)
    {
        const AssertContext context{expression, location, std::move(message)};

        if (const AssertHandler handler = GetAssertHandler())
        {
            handler(context);
        }

        std::cerr << "Fatal assertion failed: " << context.Expression << " at "
                  << context.Location.GetFile() << ":" << context.Location.GetLine() << '\n';
        if (!context.Message.empty())
        {
            std::cerr << "  " << context.Message << '\n';
        }

        std::abort();
    }

    bool Debug::EnsureFailed(
        const char* expression,
        Ant::SourceLocation location,
        std::string message)
    {
        const AssertContext context{expression, location, std::move(message)};

        if (const AssertHandler handler = GetEnsureHandler())
        {
            handler(context);
        }
        else
        {
            std::cerr << "Ensure failed: " << context.Expression << " at "
                      << context.Location.GetFile() << ":" << context.Location.GetLine() << '\n';
            if (!context.Message.empty())
            {
                std::cerr << "  " << context.Message << '\n';
            }
        }

        return false;
    }

    Debug::AssertHandler Debug::GetAssertHandler() noexcept
    {
        return g_AssertHandler;
    }

    Debug::AssertHandler Debug::GetEnsureHandler() noexcept
    {
        return g_EnsureHandler;
    }
}
