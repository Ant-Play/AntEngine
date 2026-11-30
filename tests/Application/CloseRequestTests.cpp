#include "CloseRequest.h"
#include "Logging/Log.h"
#include "Logging/LogSink.h"

#include <catch_amalgamated.hpp>

#include <cstdint>

#if defined(_WIN32)
#include "Application.h"
#include "ApplicationMessageHandler.h"
#include "Templates/SharedPtr.h"
#include "Templates/UniquePtr.h"
#include "Window.h"
#include "WindowDesc.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <functional>
#include <stdexcept>
#include <string>
#include <vector>
#endif

#if defined(_WIN32)
namespace
{
    class CallbackLogSink final : public Ant::Core::ILogSink
    {
    public:
        explicit CallbackLogSink(std::function<void(const Ant::Core::LogRecord&)> callback)
            : m_Callback(std::move(callback))
        {
        }

        void Serialize(const Ant::Core::LogRecord& record) override
        {
            m_Callback(record);
        }

    private:
        std::function<void(const Ant::Core::LogRecord&)> m_Callback;
    };

    class ScopedLogSink final
    {
    public:
        explicit ScopedLogSink(Ant::SharedPtr<Ant::Core::ILogSink> sink)
        {
            Ant::Core::Logger::Get().ClearSinks();
            Ant::Core::Logger::Get().AddSink(std::move(sink));
        }

        ScopedLogSink(const ScopedLogSink&) = delete;
        ScopedLogSink& operator=(const ScopedLogSink&) = delete;

        ~ScopedLogSink()
        {
            Ant::Core::Logger::Get().ResetToDefaultSinks();
        }
    };

    std::size_t CountMessagesContaining(
        const std::vector<std::string>& messages,
        const std::string& marker)
    {
        std::size_t count = 0;
        for (const std::string& message : messages)
        {
            if (message.find(marker) != std::string::npos)
            {
                ++count;
            }
        }
        return count;
    }

    void DrainTestQuitMessages()
    {
        MSG message{};
        while (PeekMessageW(&message, nullptr, WM_QUIT, WM_QUIT, PM_REMOVE))
        {
        }
    }

    class ApplicationWindowFixture final
    {
    public:
        ApplicationWindowFixture()
            : m_Application(Ant::Application::CreateApplication())
        {
            REQUIRE(m_Application);

            Ant::Application::WindowDesc desc;
            desc.m_Title = "Close Request Test";
            desc.m_bShowImmediately = false;
            m_Window = m_Application->MakeWindow(desc);
            REQUIRE(m_Window);
            REQUIRE(m_Window->IsValid());
        }

        ~ApplicationWindowFixture()
        {
            m_Application->SetMessageHandler(nullptr);
            if (m_Window)
            {
                m_Window->Destroy();
                m_Window.Reset();
            }
            DrainTestQuitMessages();
        }

        ApplicationWindowFixture(const ApplicationWindowFixture&) = delete;
        ApplicationWindowFixture& operator=(const ApplicationWindowFixture&) = delete;

        Ant::UniquePtr<Ant::Application::IApplication> m_Application;
        Ant::SharedPtr<Ant::Application::IWindow> m_Window;
    };

    class ScriptedCloseHandler final : public Ant::Application::IApplicationMessageHandler
    {
    public:
        Ant::Application::NativeWindowMessageResult OnRawWindowMessage(
            Ant::Application::IWindow&,
            void*,
            std::uint32_t message,
            std::uintptr_t,
            std::intptr_t) override
        {
            if (message == m_RawHandledMessage)
            {
                ++m_HandledRawMessageCount;
                return Ant::Application::NativeWindowMessageResult::Handled(0);
            }
            return Ant::Application::NativeWindowMessageResult::Unhandled();
        }

        Ant::Application::CloseDecision OnCloseRequested(
            Ant::Application::IWindow& window,
            Ant::Application::CloseRequestId requestId,
            Ant::Application::CloseReason reason) override
        {
            ++m_NotificationCount;
            m_LastWindow = &window;
            m_LastRequestId = requestId;
            m_LastReason = reason;
            m_RequestIds.push_back(requestId);
            m_Reasons.push_back(reason);
            if (m_OnRequest)
            {
                m_OnRequest(window, requestId, reason);
            }
            return m_Decision;
        }

        Ant::Application::CloseDecision m_Decision =
            Ant::Application::CloseDecision::Allow;
        int m_NotificationCount = 0;
        Ant::Application::IWindow* m_LastWindow = nullptr;
        Ant::Application::CloseRequestId m_LastRequestId;
        Ant::Application::CloseReason m_LastReason =
            Ant::Application::CloseReason::WindowClose;
        std::vector<Ant::Application::CloseRequestId> m_RequestIds;
        std::vector<Ant::Application::CloseReason> m_Reasons;
        std::function<void(
            Ant::Application::IWindow&,
            Ant::Application::CloseRequestId,
            Ant::Application::CloseReason)> m_OnRequest;
        std::uint32_t m_RawHandledMessage = 0;
        int m_HandledRawMessageCount = 0;
    };
}
#endif

#if defined(_WIN32)
TEST_CASE(
    "WindowsApplication coalesces repeated WM_CLOSE per window",
    "[Application][Windows][CloseRequest]")
{
    using namespace Ant::Application;

    ApplicationWindowFixture fixture;
    ScriptedCloseHandler handler;
    handler.m_Decision = CloseDecision::Defer;
    handler.m_RawHandledMessage = WM_CLOSE;
    fixture.m_Application->SetMessageHandler(&handler);

    const auto hwnd = static_cast<HWND>(fixture.m_Window->GetNativeHandle());
    REQUIRE(hwnd != nullptr);

    CHECK(SendMessageW(hwnd, WM_CLOSE, 0, 0) == 0);
    REQUIRE(handler.m_NotificationCount == 1);
    REQUIRE(handler.m_LastRequestId.IsValid());
    CHECK(handler.m_LastReason == CloseReason::WindowClose);
    CHECK(handler.m_LastWindow == fixture.m_Window.Get());
    CHECK(handler.m_HandledRawMessageCount == 0);

    CHECK(SendMessageW(hwnd, WM_CLOSE, 0, 0) == 0);
    CHECK(handler.m_NotificationCount == 1);
    CHECK(handler.m_HandledRawMessageCount == 0);
    CHECK_FALSE(fixture.m_Application->ShouldQuit());

    CHECK(
        fixture.m_Application->ResolveDeferredClose(
            *fixture.m_Window,
            handler.m_LastRequestId,
            CloseResolution::Cancel) == CloseResolutionStatus::AppliedCancel);
}

TEST_CASE(
    "WindowsApplication lifecycle messages bypass the raw hook",
    "[Application][Windows][CloseRequest]")
{
    using namespace Ant::Application;

    std::vector<std::string> messages;
    auto sink = Ant::MakeShared<CallbackLogSink>(
        [&](const Ant::Core::LogRecord& record)
        {
            messages.push_back(record.m_Message);
        });
    const ScopedLogSink scopedSink(std::move(sink));

    ApplicationWindowFixture fixture;
    ScriptedCloseHandler handler;
    handler.m_Decision = CloseDecision::Defer;
    handler.m_RawHandledMessage = WM_DESTROY;
    fixture.m_Application->SetMessageHandler(&handler);

    const CloseRequestResult deferred = fixture.m_Application->RequestClose(
        *fixture.m_Window,
        CloseReason::WindowClose);
    REQUIRE(deferred.m_Status == CloseRequestStatus::Deferred);

    fixture.m_Window->Destroy();

    CHECK_FALSE(fixture.m_Window->IsValid());
    CHECK(fixture.m_Application->ShouldQuit());
    CHECK(handler.m_HandledRawMessageCount == 0);
    CHECK(CountMessagesContaining(
        messages,
        "[ApplicationClose] Action=Bypass Reason=WM_DESTROY") == 1);
    CHECK(
        fixture.m_Application->ResolveDeferredClose(
            *fixture.m_Window,
            deferred.m_RequestId,
            CloseResolution::Cancel) ==
        CloseResolutionStatus::RejectedStaleOrDuplicate);
}

TEST_CASE(
    "WindowsApplication logs only the first non-vetoable terminal bypass",
    "[Application][Windows][CloseRequest]")
{
    SECTION("a pumped WM_QUIT is logged and later destroy cleanup is silent")
    {
        std::vector<std::string> messages;
        auto sink = Ant::MakeShared<CallbackLogSink>(
            [&](const Ant::Core::LogRecord& record)
            {
                messages.push_back(record.m_Message);
            });
        const ScopedLogSink scopedSink(std::move(sink));

        {
            ApplicationWindowFixture fixture;
            PostQuitMessage(0);
            fixture.m_Application->PumpMessages(0.0f);
            CHECK(fixture.m_Application->ShouldQuit());
        }

        CHECK(CountMessagesContaining(
            messages,
            "[ApplicationClose] Action=Bypass Reason=WM_QUIT") == 1);
        CHECK(CountMessagesContaining(
            messages,
            "[ApplicationClose] Action=Bypass Reason=WM_DESTROY") == 0);
    }

    SECTION("an allowed close makes later destroy cleanup silent")
    {
        std::vector<std::string> messages;
        auto sink = Ant::MakeShared<CallbackLogSink>(
            [&](const Ant::Core::LogRecord& record)
            {
                messages.push_back(record.m_Message);
            });
        const ScopedLogSink scopedSink(std::move(sink));

        {
            ApplicationWindowFixture fixture;
            ScriptedCloseHandler handler;
            handler.m_Decision = Ant::Application::CloseDecision::Allow;
            fixture.m_Application->SetMessageHandler(&handler);
            const auto hwnd = static_cast<HWND>(fixture.m_Window->GetNativeHandle());
            REQUIRE(hwnd != nullptr);
            CHECK(SendMessageW(hwnd, WM_CLOSE, 0, 0) == 0);
            CHECK(fixture.m_Application->ShouldQuit());
        }

        CHECK(CountMessagesContaining(
            messages,
            "[ApplicationClose] Action=Bypass Reason=WM_DESTROY") == 0);
        CHECK(CountMessagesContaining(
            messages,
            "[ApplicationClose] Action=Bypass Reason=WM_QUIT") == 0);
    }
}

TEST_CASE(
    "Application fatal close bypasses veto and clears pending state",
    "[Application][CloseRequest]")
{
    using namespace Ant::Application;

    ApplicationWindowFixture fixture;
    ScriptedCloseHandler handler;
    handler.m_Decision = CloseDecision::Defer;
    fixture.m_Application->SetMessageHandler(&handler);

    WindowDesc desc;
    desc.m_Title = "Other Fatal Close Window";
    desc.m_bShowImmediately = false;
    Ant::SharedPtr<IWindow> otherWindow = fixture.m_Application->MakeWindow(desc);
    REQUIRE(otherWindow);

    const CloseRequestResult mainOrdinary = fixture.m_Application->RequestClose(
        *fixture.m_Window,
        CloseReason::WindowClose);
    const CloseRequestResult otherOrdinary = fixture.m_Application->RequestClose(
        *otherWindow,
        CloseReason::ProjectSwitch);
    REQUIRE(mainOrdinary.m_Status == CloseRequestStatus::Deferred);
    REQUIRE(otherOrdinary.m_Status == CloseRequestStatus::Deferred);

    bool bIssuedNestedFatal = false;
    CloseRequestResult nestedFatal;
    CloseRequestResult nestedFatalOtherWindow;
    CloseRequestResult nestedDuringFatal;
    handler.m_OnRequest = [&](IWindow& callbackWindow, CloseRequestId, CloseReason reason)
    {
        if (reason == CloseReason::FatalShutdown && !bIssuedNestedFatal)
        {
            bIssuedNestedFatal = true;
            nestedFatal = fixture.m_Application->RequestClose(
                callbackWindow,
                CloseReason::FatalShutdown);
            nestedFatalOtherWindow = fixture.m_Application->RequestClose(
                *otherWindow,
                CloseReason::FatalShutdown);
            nestedDuringFatal = fixture.m_Application->RequestClose(
                *otherWindow,
                CloseReason::DocumentReplacement);
        }
    };

    const CloseRequestResult fatal = fixture.m_Application->RequestClose(
        *fixture.m_Window,
        CloseReason::FatalShutdown);

    CHECK(fatal.m_Status == CloseRequestStatus::Allowed);
    CHECK(fatal.m_RequestId.IsValid());
    CHECK_FALSE(fatal.m_RequestId == mainOrdinary.m_RequestId);
    CHECK_FALSE(fatal.m_RequestId == otherOrdinary.m_RequestId);
    CHECK_FALSE(fixture.m_Application->ShouldQuit());
    CHECK(nestedFatal.m_Status == CloseRequestStatus::Allowed);
    CHECK(nestedFatal.m_RequestId == fatal.m_RequestId);
    CHECK(nestedFatalOtherWindow.m_Status == CloseRequestStatus::Allowed);
    CHECK(nestedFatalOtherWindow.m_RequestId == fatal.m_RequestId);
    REQUIRE(nestedDuringFatal.m_Status == CloseRequestStatus::Deferred);
    REQUIRE(nestedDuringFatal.m_RequestId.IsValid());
    CHECK(handler.m_NotificationCount == 4);
    REQUIRE(handler.m_Reasons.size() == 4);
    CHECK(handler.m_Reasons[0] == CloseReason::WindowClose);
    CHECK(handler.m_Reasons[1] == CloseReason::ProjectSwitch);
    CHECK(handler.m_Reasons[2] == CloseReason::FatalShutdown);
    CHECK(handler.m_Reasons[3] == CloseReason::DocumentReplacement);
    CHECK(
        fixture.m_Application->ResolveDeferredClose(
            *fixture.m_Window,
            mainOrdinary.m_RequestId,
            CloseResolution::Cancel) ==
        CloseResolutionStatus::RejectedStaleOrDuplicate);
    CHECK(
        fixture.m_Application->ResolveDeferredClose(
            *otherWindow,
            otherOrdinary.m_RequestId,
            CloseResolution::Cancel) ==
        CloseResolutionStatus::RejectedStaleOrDuplicate);
    CHECK(
        fixture.m_Application->ResolveDeferredClose(
            *otherWindow,
            nestedDuringFatal.m_RequestId,
            CloseResolution::Cancel) ==
        CloseResolutionStatus::RejectedStaleOrDuplicate);
    CHECK(
        fixture.m_Application->ResolveDeferredClose(
            *fixture.m_Window,
            fatal.m_RequestId,
            CloseResolution::Cancel) ==
        CloseResolutionStatus::RejectedStaleOrDuplicate);

    fixture.m_Application->RequestQuit();
    otherWindow->Destroy();
    otherWindow.Reset();
}

TEST_CASE(
    "Application deferred close resolution fails closed",
    "[Application][CloseRequest]")
{
    using namespace Ant::Application;

    SECTION("zero and invalid enum resolutions preserve the genuine request")
    {
        ApplicationWindowFixture fixture;
        ScriptedCloseHandler handler;
        handler.m_Decision = CloseDecision::Defer;
        fixture.m_Application->SetMessageHandler(&handler);
        const CloseRequestResult deferred = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::WindowClose);
        REQUIRE(deferred.m_Status == CloseRequestStatus::Deferred);

        CHECK(
            fixture.m_Application->ResolveDeferredClose(
                *fixture.m_Window,
                CloseRequestId{},
                CloseResolution::Cancel) == CloseResolutionStatus::RejectedInvalid);
        CHECK(
            fixture.m_Application->ResolveDeferredClose(
                *fixture.m_Window,
                deferred.m_RequestId,
                static_cast<CloseResolution>(0xff)) ==
            CloseResolutionStatus::RejectedInvalid);
        CHECK_FALSE(fixture.m_Application->ShouldQuit());
        CHECK(handler.m_NotificationCount == 1);
        CHECK(
            fixture.m_Application->ResolveDeferredClose(
                *fixture.m_Window,
                deferred.m_RequestId,
                CloseResolution::Cancel) == CloseResolutionStatus::AppliedCancel);
    }

    SECTION("never-issued and duplicate ids are stale")
    {
        ApplicationWindowFixture fixture;
        ScriptedCloseHandler handler;
        handler.m_Decision = CloseDecision::Defer;
        fixture.m_Application->SetMessageHandler(&handler);
        const CloseRequestResult deferred = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::WindowClose);
        REQUIRE(deferred.m_Status == CloseRequestStatus::Deferred);

        CHECK(
            fixture.m_Application->ResolveDeferredClose(
                *fixture.m_Window,
                CloseRequestId{0xfedcba9876543210ull},
                CloseResolution::Cancel) ==
            CloseResolutionStatus::RejectedStaleOrDuplicate);
        CHECK_FALSE(fixture.m_Application->ShouldQuit());
        CHECK(handler.m_NotificationCount == 1);
        REQUIRE(
            fixture.m_Application->ResolveDeferredClose(
                *fixture.m_Window,
                deferred.m_RequestId,
                CloseResolution::Cancel) == CloseResolutionStatus::AppliedCancel);
        CHECK(
            fixture.m_Application->ResolveDeferredClose(
                *fixture.m_Window,
                deferred.m_RequestId,
                CloseResolution::Allow) ==
            CloseResolutionStatus::RejectedStaleOrDuplicate);
        CHECK_FALSE(fixture.m_Application->ShouldQuit());
    }

    SECTION("a live id is bound to its exact window")
    {
        ApplicationWindowFixture fixture;
        ScriptedCloseHandler handler;
        handler.m_Decision = CloseDecision::Defer;
        fixture.m_Application->SetMessageHandler(&handler);

        WindowDesc desc;
        desc.m_Title = "Other Close Request Window";
        desc.m_bShowImmediately = false;
        Ant::SharedPtr<IWindow> otherWindow = fixture.m_Application->MakeWindow(desc);
        REQUIRE(otherWindow);

        const CloseRequestResult deferred = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::ProjectSwitch);
        REQUIRE(deferred.m_Status == CloseRequestStatus::Deferred);

        CHECK(
            fixture.m_Application->ResolveDeferredClose(
                *otherWindow,
                deferred.m_RequestId,
                CloseResolution::Cancel) == CloseResolutionStatus::RejectedWrongWindow);
        CHECK_FALSE(fixture.m_Application->ShouldQuit());
        CHECK(handler.m_NotificationCount == 1);
        CHECK(
            fixture.m_Application->ResolveDeferredClose(
                *fixture.m_Window,
                deferred.m_RequestId,
                CloseResolution::Cancel) == CloseResolutionStatus::AppliedCancel);

        otherWindow->Destroy();
        otherWindow.Reset();
    }

    SECTION("resolution during notification cannot consume the request")
    {
        ApplicationWindowFixture fixture;
        ScriptedCloseHandler handler;
        handler.m_Decision = CloseDecision::Defer;
        CloseResolutionStatus nestedStatus = CloseResolutionStatus::AppliedAllow;
        handler.m_OnRequest = [&](IWindow& window, CloseRequestId requestId, CloseReason)
        {
            nestedStatus = fixture.m_Application->ResolveDeferredClose(
                window,
                requestId,
                CloseResolution::Cancel);
        };
        fixture.m_Application->SetMessageHandler(&handler);

        const CloseRequestResult deferred = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::DocumentReplacement);

        REQUIRE(deferred.m_Status == CloseRequestStatus::Deferred);
        CHECK(nestedStatus == CloseResolutionStatus::RejectedNotDeferred);
        CHECK_FALSE(fixture.m_Application->ShouldQuit());
        CHECK(handler.m_NotificationCount == 1);
        CHECK(
            fixture.m_Application->ResolveDeferredClose(
                *fixture.m_Window,
                deferred.m_RequestId,
                CloseResolution::Cancel) == CloseResolutionStatus::AppliedCancel);
    }
}

TEST_CASE(
    "Application close handler reentrancy cannot duplicate or resurrect requests",
    "[Application][CloseRequest][Reentrancy]")
{
    using namespace Ant::Application;

    SECTION("recursive same-window requests coalesce onto the notifying id")
    {
        ApplicationWindowFixture fixture;
        ScriptedCloseHandler handler;
        handler.m_Decision = CloseDecision::Defer;
        CloseRequestResult nestedResult;
        handler.m_OnRequest = [&](IWindow& window, CloseRequestId, CloseReason)
        {
            nestedResult = fixture.m_Application->RequestClose(
                window,
                CloseReason::ProjectSwitch);
        };
        fixture.m_Application->SetMessageHandler(&handler);

        const CloseRequestResult outerResult = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::WindowClose);

        REQUIRE(outerResult.m_Status == CloseRequestStatus::Deferred);
        CHECK(nestedResult.m_Status == CloseRequestStatus::Coalesced);
        CHECK(nestedResult.m_RequestId == outerResult.m_RequestId);
        CHECK(handler.m_NotificationCount == 1);
        CHECK(handler.m_LastReason == CloseReason::WindowClose);
        CHECK(
            fixture.m_Application->ResolveDeferredClose(
                *fixture.m_Window,
                outerResult.m_RequestId,
                CloseResolution::Cancel) == CloseResolutionStatus::AppliedCancel);
    }

    SECTION("another-window reentry may grow the pending map without invalidating the outer request")
    {
        ApplicationWindowFixture fixture;
        ScriptedCloseHandler handler;
        handler.m_Decision = CloseDecision::Defer;

        std::vector<Ant::SharedPtr<IWindow>> otherWindows;
        otherWindows.reserve(32);
        for (int index = 0; index < 32; ++index)
        {
            WindowDesc desc;
            desc.m_Title = "Reentrant Close Window";
            desc.m_bShowImmediately = false;
            auto window = fixture.m_Application->MakeWindow(desc);
            REQUIRE(window);
            otherWindows.push_back(std::move(window));
        }

        std::vector<CloseRequestResult> nestedResults;
        handler.m_OnRequest = [&](IWindow& window, CloseRequestId, CloseReason)
        {
            if (&window != fixture.m_Window.Get())
            {
                return;
            }

            nestedResults.reserve(otherWindows.size());
            for (const auto& otherWindow : otherWindows)
            {
                nestedResults.push_back(fixture.m_Application->RequestClose(
                    *otherWindow,
                    CloseReason::DocumentReplacement));
            }
        };
        fixture.m_Application->SetMessageHandler(&handler);

        const CloseRequestResult outerResult = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::WindowClose);

        REQUIRE(outerResult.m_Status == CloseRequestStatus::Deferred);
        REQUIRE(nestedResults.size() == otherWindows.size());
        CHECK(handler.m_NotificationCount == 33);
        CHECK_FALSE(fixture.m_Application->ShouldQuit());
        for (std::size_t index = 0; index < nestedResults.size(); ++index)
        {
            REQUIRE(nestedResults[index].m_Status == CloseRequestStatus::Deferred);
            CHECK(
                fixture.m_Application->ResolveDeferredClose(
                    *otherWindows[index],
                    nestedResults[index].m_RequestId,
                    CloseResolution::Cancel) == CloseResolutionStatus::AppliedCancel);
        }
        CHECK(
            fixture.m_Application->ResolveDeferredClose(
                *fixture.m_Window,
                outerResult.m_RequestId,
                CloseResolution::Cancel) == CloseResolutionStatus::AppliedCancel);
    }

    SECTION("synchronous resolution during notification leaves the deferred request intact")
    {
        ApplicationWindowFixture fixture;
        ScriptedCloseHandler handler;
        handler.m_Decision = CloseDecision::Defer;
        CloseResolutionStatus nestedStatus = CloseResolutionStatus::AppliedAllow;
        handler.m_OnRequest = [&](IWindow& window, CloseRequestId requestId, CloseReason)
        {
            nestedStatus = fixture.m_Application->ResolveDeferredClose(
                window,
                requestId,
                CloseResolution::Allow);
        };
        fixture.m_Application->SetMessageHandler(&handler);

        const CloseRequestResult deferred = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::WindowClose);

        REQUIRE(deferred.m_Status == CloseRequestStatus::Deferred);
        CHECK(nestedStatus == CloseResolutionStatus::RejectedNotDeferred);
        CHECK(
            fixture.m_Application->ResolveDeferredClose(
                *fixture.m_Window,
                deferred.m_RequestId,
                CloseResolution::Cancel) == CloseResolutionStatus::AppliedCancel);
    }

    SECTION("handler exceptions and invalid decisions fail closed as Cancel")
    {
        ApplicationWindowFixture fixture;
        ScriptedCloseHandler handler;
        handler.m_OnRequest = [](IWindow&, CloseRequestId, CloseReason)
        {
            throw std::runtime_error("close handler failure");
        };
        fixture.m_Application->SetMessageHandler(&handler);

        const CloseRequestResult exceptionResult = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::WindowClose);
        CHECK(exceptionResult.m_Status == CloseRequestStatus::Canceled);
        CHECK_FALSE(fixture.m_Application->ShouldQuit());

        handler.m_OnRequest = {};
        handler.m_Decision = static_cast<CloseDecision>(0xff);
        const CloseRequestResult invalidResult = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::EngineExit);
        CHECK(invalidResult.m_Status == CloseRequestStatus::Canceled);
        CHECK_FALSE(exceptionResult.m_RequestId == invalidResult.m_RequestId);
        CHECK(handler.m_NotificationCount == 2);
        CHECK_FALSE(fixture.m_Application->ShouldQuit());
    }

    SECTION("callback-driven window destruction invalidates without resurrection")
    {
        ApplicationWindowFixture fixture;
        ScriptedCloseHandler handler;
        handler.m_Decision = CloseDecision::Defer;
        handler.m_OnRequest = [](IWindow& window, CloseRequestId, CloseReason)
        {
            window.Destroy();
        };
        fixture.m_Application->SetMessageHandler(&handler);

        const CloseRequestResult result = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::WindowClose);

        CHECK(result.m_Status == CloseRequestStatus::Rejected);
        CHECK(result.m_RequestId == CloseRequestId{});
        CHECK_FALSE(fixture.m_Window->IsValid());
        CHECK(fixture.m_Application->ShouldQuit());
        CHECK(
            fixture.m_Application->ResolveDeferredClose(
                *fixture.m_Window,
                handler.m_LastRequestId,
                CloseResolution::Cancel) ==
            CloseResolutionStatus::RejectedStaleOrDuplicate);
    }

    SECTION("handler replacement invalidates a deferred request")
    {
        ApplicationWindowFixture fixture;
        ScriptedCloseHandler originalHandler;
        originalHandler.m_Decision = CloseDecision::Defer;
        ScriptedCloseHandler replacementHandler;
        fixture.m_Application->SetMessageHandler(&originalHandler);

        const CloseRequestResult deferred = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::WindowClose);
        REQUIRE(deferred.m_Status == CloseRequestStatus::Deferred);

        fixture.m_Application->SetMessageHandler(&replacementHandler);

        CHECK(
            fixture.m_Application->ResolveDeferredClose(
                *fixture.m_Window,
                deferred.m_RequestId,
                CloseResolution::Cancel) ==
            CloseResolutionStatus::RejectedStaleOrDuplicate);
        CHECK(originalHandler.m_NotificationCount == 1);
        CHECK(replacementHandler.m_NotificationCount == 0);
        CHECK_FALSE(fixture.m_Application->ShouldQuit());
    }
}

TEST_CASE(
    "Application terminal close state is absorbing",
    "[Application][CloseRequest]")
{
    using namespace Ant::Application;

    SECTION("an allowed WM_CLOSE suppresses every later close notification")
    {
        ApplicationWindowFixture fixture;
        ScriptedCloseHandler handler;
        handler.m_Decision = CloseDecision::Allow;
        fixture.m_Application->SetMessageHandler(&handler);
        const auto hwnd = static_cast<HWND>(fixture.m_Window->GetNativeHandle());
        REQUIRE(hwnd != nullptr);

        CHECK(SendMessageW(hwnd, WM_CLOSE, 0, 0) == 0);
        REQUIRE(fixture.m_Application->ShouldQuit());
        REQUIRE(handler.m_NotificationCount == 1);
        const CloseRequestId firstRequestId = handler.m_LastRequestId;

        CHECK(SendMessageW(hwnd, WM_CLOSE, 0, 0) == 0);
        CHECK(handler.m_NotificationCount == 1);
        CHECK(handler.m_LastRequestId == firstRequestId);

        const CloseRequestResult directResult = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::ProjectSwitch);
        CHECK(directResult.m_Status == CloseRequestStatus::Rejected);
        CHECK_FALSE(directResult.m_RequestId.IsValid());
        CHECK(handler.m_NotificationCount == 1);
    }

    SECTION("direct RequestQuit rejects close without allocating or notifying")
    {
        ApplicationWindowFixture fixture;
        ScriptedCloseHandler handler;
        fixture.m_Application->SetMessageHandler(&handler);
        fixture.m_Application->RequestQuit();

        const CloseRequestResult result = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::EngineExit);

        CHECK(result.m_Status == CloseRequestStatus::Rejected);
        CHECK_FALSE(result.m_RequestId.IsValid());
        CHECK(handler.m_NotificationCount == 0);
        CHECK(fixture.m_Application->ShouldQuit());
    }
}
#endif

TEST_CASE("CloseRequestId reserves zero as invalid", "[Application][CloseRequest]")
{
    using Ant::Application::CloseRequestId;

    CHECK_FALSE(CloseRequestId{}.IsValid());
    CHECK(CloseRequestId{1}.IsValid());
    CHECK(CloseRequestId{17} == CloseRequestId{17});
    CHECK_FALSE(CloseRequestId{17} == CloseRequestId{18});
}

TEST_CASE(
    "Close request value types expose platform-neutral decisions",
    "[Application][CloseRequest]")
{
    using namespace Ant::Application;

    const CloseRequestResult result{
        .m_RequestId = CloseRequestId{42},
        .m_Status = CloseRequestStatus::Deferred,
    };

    CHECK(result.m_RequestId.IsValid());
    CHECK(result.m_Status == CloseRequestStatus::Deferred);
    CHECK(CloseReason::WindowClose != CloseReason::FatalShutdown);
    CHECK(CloseDecision::Allow != CloseDecision::Cancel);
    CHECK(CloseDecision::Defer != CloseDecision::Cancel);
    CHECK(CloseResolution::Allow != CloseResolution::Cancel);
    CHECK(CloseResolutionStatus::AppliedAllow != CloseResolutionStatus::RejectedInvalid);
}

#if defined(_WIN32)
TEST_CASE(
    "Application close requests apply Allow Cancel and Defer",
    "[Application][CloseRequest]")
{
    using namespace Ant::Application;

    SECTION("Allow reports the exact request and leaves continuation to the source")
    {
        ApplicationWindowFixture fixture;
        ScriptedCloseHandler handler;
        handler.m_Decision = CloseDecision::Allow;
        fixture.m_Application->SetMessageHandler(&handler);

        const CloseRequestResult result = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::EngineExit);

        CHECK(result.m_Status == CloseRequestStatus::Allowed);
        CHECK(result.m_RequestId.IsValid());
        CHECK(handler.m_NotificationCount == 1);
        CHECK(handler.m_LastWindow == fixture.m_Window.Get());
        CHECK(handler.m_LastRequestId == result.m_RequestId);
        CHECK(handler.m_LastReason == CloseReason::EngineExit);
        CHECK_FALSE(fixture.m_Application->ShouldQuit());
    }

    SECTION("Cancel consumes the request and the next request receives a new id")
    {
        ApplicationWindowFixture fixture;
        ScriptedCloseHandler handler;
        handler.m_Decision = CloseDecision::Cancel;
        fixture.m_Application->SetMessageHandler(&handler);

        const CloseRequestResult canceled = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::WindowClose);
        const CloseRequestResult next = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::ProjectSwitch);

        CHECK(canceled.m_Status == CloseRequestStatus::Canceled);
        CHECK(next.m_Status == CloseRequestStatus::Canceled);
        CHECK(canceled.m_RequestId.IsValid());
        CHECK(next.m_RequestId.IsValid());
        CHECK_FALSE(canceled.m_RequestId == next.m_RequestId);
        CHECK(handler.m_NotificationCount == 2);
        CHECK_FALSE(fixture.m_Application->ShouldQuit());
    }

    SECTION("Defer stays alive until its source applies an accepted resolution")
    {
        ApplicationWindowFixture fixture;
        ScriptedCloseHandler handler;
        handler.m_Decision = CloseDecision::Defer;
        fixture.m_Application->SetMessageHandler(&handler);

        const CloseRequestResult deferred = fixture.m_Application->RequestClose(
            *fixture.m_Window,
            CloseReason::DocumentReplacement);

        REQUIRE(deferred.m_Status == CloseRequestStatus::Deferred);
        REQUIRE(deferred.m_RequestId.IsValid());
        CHECK_FALSE(fixture.m_Application->ShouldQuit());

        const CloseResolutionStatus resolution =
            fixture.m_Application->ResolveDeferredClose(
                *fixture.m_Window,
                deferred.m_RequestId,
                CloseResolution::Allow);
        REQUIRE(resolution == CloseResolutionStatus::AppliedAllow);
        CHECK_FALSE(fixture.m_Application->ShouldQuit());

        fixture.m_Application->RequestQuit();
        CHECK(fixture.m_Application->ShouldQuit());
    }

    SECTION("WM_CLOSE keeps the default allow behavior without a handler")
    {
        ApplicationWindowFixture fixture;
        const auto hwnd = static_cast<HWND>(fixture.m_Window->GetNativeHandle());
        REQUIRE(hwnd != nullptr);

        CHECK(SendMessageW(hwnd, WM_CLOSE, 0, 0) == 0);
        CHECK(fixture.m_Application->ShouldQuit());
        CHECK(fixture.m_Window->IsValid());
    }
}
#endif
