#include "Misc/Assert.h"

#include "Logging/Log.h"
#include "Misc/DiagnosticsReport.h"

#include <atomic>
#include <cstdlib>
#include <iostream>
#include <sstream>
#include <string_view>
#include <thread>
#include <utility>

namespace Ant::Core
{
    namespace
    {
        std::atomic<Debug::AssertHandler> g_AssertHandler = nullptr;
        std::atomic<Debug::AssertHandler> g_EnsureHandler = nullptr;
        std::atomic<Debug::DiagnosticsReportHandler> g_DiagnosticsReportHandler = nullptr;

        std::string BuildFailureLogMessage(const char* prefix, const AssertContext& context)
        {
            if (context.Message.empty())
            {
                return std::format("{}: {}", prefix, context.Expression);
            }

            return std::format("{}: {} - {}", prefix, context.Expression, context.Message);
        }

        bool IsFatalLogAssertion(const AssertContext& context) noexcept
        {
            return std::string_view(context.Expression) == "ANT_LOG Fatal";
        }

        std::string ThreadIdToString()
        {
            std::ostringstream output;
            output << std::this_thread::get_id();
            return output.str();
        }

        DiagnosticsReport BuildDiagnosticsReport(
            DiagnosticsReportKind kind,
            const AssertContext& context)
        {
            DiagnosticsReport report;
            report.m_Kind = kind;
            report.m_Expression = context.Expression;
            report.m_Message = context.Message;
            report.m_Source = context.Location;
            report.m_ThreadIdText = ThreadIdToString();
            report.m_Backlog = Logger::Get().SnapshotBacklog();
            return report;
        }

        void DispatchDiagnosticsReport(const DiagnosticsReport& report)
        {
            if (const Debug::DiagnosticsReportHandler handler =
                    g_DiagnosticsReportHandler.load(std::memory_order_acquire))
            {
                handler(report);
            }
        }
    }

    void Debug::SetAssertHandler(AssertHandler handler) noexcept
    {
        g_AssertHandler.store(handler, std::memory_order_release);
    }

    void Debug::SetEnsureHandler(AssertHandler handler) noexcept
    {
        g_EnsureHandler.store(handler, std::memory_order_release);
    }

    void Debug::SetDiagnosticsReportHandler(DiagnosticsReportHandler handler) noexcept
    {
        g_DiagnosticsReportHandler.store(handler, std::memory_order_release);
    }

    Debug::NoRecursionScope::NoRecursionScope(int& depth, Ant::SourceLocation location)
        : m_Depth(depth)
    {
        if (m_Depth > 0)
        {
            CheckFailed("ANT_CHECK_NO_RECURSION", location, "Recursive call detected");
        }

        ++m_Depth;
        m_bEntered = true;
    }

    Debug::NoRecursionScope::~NoRecursionScope()
    {
        if (m_bEntered)
        {
            --m_Depth;
        }
    }

    [[noreturn]] void Debug::CheckFailed(
        const char* expression,
        Ant::SourceLocation location,
        std::string message)
    {
        const AssertContext context{expression, location, std::move(message)};

        if (!IsFatalLogAssertion(context))
        {
            Logger::Get().Log(
                LogCore,
                LogVerbosity::Fatal,
                context.Location,
                BuildFailureLogMessage("Check failed", context),
                LogFatalBehavior::RecordOnly);
        }

        DispatchDiagnosticsReport(BuildDiagnosticsReport(DiagnosticsReportKind::Fatal, context));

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

        Logger::Get().Log(
            LogCore,
            LogVerbosity::Warning,
            context.Location,
            BuildFailureLogMessage("Ensure failed", context));
        DispatchDiagnosticsReport(BuildDiagnosticsReport(DiagnosticsReportKind::Ensure, context));

        return false;
    }

    bool Debug::EnsureFailedAlways(
        const char* expression,
        Ant::SourceLocation location,
        std::string message)
    {
        return EnsureFailed(expression, location, std::move(message));
    }

    Debug::AssertHandler Debug::GetAssertHandler() noexcept
    {
        return g_AssertHandler.load(std::memory_order_acquire);
    }

    Debug::AssertHandler Debug::GetEnsureHandler() noexcept
    {
        return g_EnsureHandler.load(std::memory_order_acquire);
    }

    Debug::DiagnosticsReportHandler Debug::GetDiagnosticsReportHandler() noexcept
    {
        return g_DiagnosticsReportHandler.load(std::memory_order_acquire);
    }
}
