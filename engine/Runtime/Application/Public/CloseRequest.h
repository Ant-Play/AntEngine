#pragma once

#include <cstdint>

namespace Ant::Application
{
    struct CloseRequestId final
    {
        std::uint64_t m_Value = 0;

        [[nodiscard]] constexpr bool IsValid() const noexcept
        {
            return m_Value != 0;
        }

        friend constexpr bool operator==(
            const CloseRequestId&,
            const CloseRequestId&) noexcept = default;
    };

    enum class CloseReason : std::uint8_t
    {
        WindowClose,
        EngineExit,
        MaxFrames,
        DocumentReplacement,
        ProjectSwitch,
        FatalShutdown,
    };

    enum class CloseDecision : std::uint8_t
    {
        Allow,
        Cancel,
        Defer,
    };

    enum class CloseResolution : std::uint8_t
    {
        Allow,
        Cancel,
    };

    enum class CloseRequestStatus : std::uint8_t
    {
        Allowed,
        Canceled,
        Deferred,
        Coalesced,
        Rejected,
    };

    struct CloseRequestResult final
    {
        CloseRequestId m_RequestId;
        CloseRequestStatus m_Status = CloseRequestStatus::Rejected;
    };

    enum class CloseResolutionStatus : std::uint8_t
    {
        AppliedAllow,
        AppliedCancel,
        RejectedInvalid,
        RejectedStaleOrDuplicate,
        RejectedWrongWindow,
        RejectedNotDeferred,
    };
}
