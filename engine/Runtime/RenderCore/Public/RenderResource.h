#pragma once

#include "RHIDevice.h"

#include <string>
#include <string_view>

namespace Ant::Render
{
    enum class RenderResourceState
    {
        Uninitialized,
        Initialized,
        Released,
    };

    class RenderResource
    {
    public:
        RenderResource() = default;
        virtual ~RenderResource() = default;

        RenderResource(const RenderResource&) = delete;
        RenderResource& operator=(const RenderResource&) = delete;
        RenderResource(RenderResource&&) = delete;
        RenderResource& operator=(RenderResource&&) = delete;

        [[nodiscard]] bool InitResource(Ant::RHI::IRHIDevice& device);
        void ReleaseResource() noexcept;

        [[nodiscard]] bool IsInitialized() const noexcept;
        [[nodiscard]] RenderResourceState GetState() const noexcept;
        void SetDebugName(std::string debugName);
        [[nodiscard]] std::string_view GetDebugName() const noexcept;

    private:
        virtual bool InitRHI(Ant::RHI::IRHIDevice& device) = 0;
        virtual void ReleaseRHI() noexcept = 0;

        std::string m_DebugName;
        RenderResourceState m_State = RenderResourceState::Uninitialized;
    };
}

