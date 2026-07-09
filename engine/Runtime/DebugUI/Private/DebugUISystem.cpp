#include "DebugUISystem.h"

#include "DebugUIPanel.h"
#include "Logging/Log.h"
#include "Templates/UniquePtr.h"

#include <algorithm>
#include <exception>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogDebugUI, Log, VeryVerbose);

namespace Ant::DebugUI
{
    Ant::UniquePtr<IDebugUIBackend> CreateD3D12DebugUIBackend();

    namespace
    {
        Ant::UniquePtr<IDebugUIBackend> CreateDefaultDebugUIBackend()
        {
#if defined(_WIN32)
            return CreateD3D12DebugUIBackend();
#else
            return nullptr;
#endif
        }
    }

    DebugUISystem::DebugUISystem()
        : m_Backend(CreateDefaultDebugUIBackend())
    {
    }

    DebugUISystem::DebugUISystem(Ant::UniquePtr<IDebugUIBackend> backend)
        : m_Backend(std::move(backend))
    {
    }

    DebugUISystem::~DebugUISystem()
    {
        Shutdown();
    }

    bool DebugUISystem::Initialize(
        Ant::Application::IWindow& window,
        Ant::RHI::IRHIDevice& device,
        Ant::RHI::IRHISwapChain& swapChain,
        std::string_view debugUIIniFilename)
    {
        Shutdown();

        if (!m_Backend)
        {
            ANT_LOG(LogDebugUI, Error, "DebugUI backend unavailable");
            return false;
        }

        try
        {
            if (!m_Backend->Initialize(window, device, swapChain, debugUIIniFilename))
            {
                ANT_LOG(LogDebugUI, Error, "DebugUI backend failed to initialize");
                return false;
            }
        }
        catch (const std::exception& exception)
        {
            ANT_LOG(LogDebugUI, Error, "DebugUI backend initialization failed: {}", exception.what());
            return false;
        }

        m_bInitialized = true;
        ANT_LOG(LogDebugUI, Display, "DebugUI initialized");
        return true;
    }

    void DebugUISystem::BeginFrame()
    {
        if (!m_bInitialized || !m_Backend)
        {
            return;
        }

        m_Backend->BeginFrame();
    }

    void DebugUISystem::EndFrame()
    {
        if (!m_bInitialized || !m_Backend)
        {
            return;
        }

        m_Backend->EndFrame();
    }

    void DebugUISystem::DrawPanels(const DebugUIFrameContext& context)
    {
        DebugUIFrameContext panelContext = context;
        panelContext.m_ImageRenderer = m_Backend.Get();

        for (const PanelEntry& entry : m_Panels)
        {
            if (entry.m_Panel != nullptr)
            {
                entry.m_Panel->Draw(panelContext);
            }
        }
    }

    void DebugUISystem::Render(Ant::RHI::IRHICommandList& commandList)
    {
        if (!m_bInitialized || !m_Backend)
        {
            return;
        }

        m_Backend->Render(commandList);
    }

    bool DebugUISystem::HandleRawWindowMessage(
        void* nativeWindowHandle,
        std::uint32_t message,
        std::uintptr_t wParam,
        std::intptr_t lParam,
        std::intptr_t& outResult)
    {
        outResult = 0;
        if (!m_bInitialized || !m_Backend)
        {
            return false;
        }

        return m_Backend->ProcessRawWindowMessage(
            nativeWindowHandle,
            message,
            wParam,
            lParam,
            outResult);
    }

    void DebugUISystem::Shutdown()
    {
        if (!m_bInitialized || !m_Backend)
        {
            m_bInitialized = false;
            return;
        }

        m_Backend->Shutdown();
        m_bInitialized = false;
        ANT_LOG(LogDebugUI, Display, "DebugUI shutdown");
    }

    DebugUIPanelHandle DebugUISystem::RegisterPanel(IDebugUIPanel& panel, int priority)
    {
        const DebugUIPanelHandle handle = m_NextPanelHandle++;
        m_Panels.push_back(PanelEntry{
            .m_Handle = handle,
            .m_Panel = &panel,
            .m_Priority = priority,
            .m_RegistrationOrder = m_NextRegistrationOrder++,
        });
        SortPanels();
        return handle;
    }

    bool DebugUISystem::UnregisterPanel(DebugUIPanelHandle handle)
    {
        const auto oldEnd = m_Panels.end();
        const auto newEnd = std::remove_if(
            m_Panels.begin(),
            m_Panels.end(),
            [handle](const PanelEntry& entry)
            {
                return entry.m_Handle == handle;
            });
        if (newEnd == oldEnd)
        {
            return false;
        }

        m_Panels.erase(newEnd, oldEnd);
        return true;
    }

    bool DebugUISystem::IsInitialized() const noexcept
    {
        return m_bInitialized;
    }

    void DebugUISystem::SortPanels()
    {
        std::sort(
            m_Panels.begin(),
            m_Panels.end(),
            [](const PanelEntry& lhs, const PanelEntry& rhs)
            {
                if (lhs.m_Priority != rhs.m_Priority)
                {
                    return lhs.m_Priority < rhs.m_Priority;
                }

                return lhs.m_RegistrationOrder < rhs.m_RegistrationOrder;
            });
    }
}
