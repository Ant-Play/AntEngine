#include "RenderResource.h"

#include <utility>

namespace Ant::Render
{
    bool RenderResource::InitResource(Ant::RHI::IRHIDevice& device)
    {
        if (m_State == RenderResourceState::Initialized)
        {
            return true;
        }

        try
        {
            if (!InitRHI(device))
            {
                m_State = RenderResourceState::Uninitialized;
                return false;
            }
        }
        catch (...)
        {
            m_State = RenderResourceState::Uninitialized;
            throw;
        }

        m_State = RenderResourceState::Initialized;
        return true;
    }

    void RenderResource::ReleaseResource() noexcept
    {
        if (m_State != RenderResourceState::Initialized)
        {
            return;
        }

        ReleaseRHI();
        m_State = RenderResourceState::Released;
    }

    bool RenderResource::IsInitialized() const noexcept
    {
        return m_State == RenderResourceState::Initialized;
    }

    RenderResourceState RenderResource::GetState() const noexcept
    {
        return m_State;
    }

    void RenderResource::SetDebugName(std::string debugName)
    {
        m_DebugName = std::move(debugName);
    }

    std::string_view RenderResource::GetDebugName() const noexcept
    {
        return m_DebugName;
    }
}
