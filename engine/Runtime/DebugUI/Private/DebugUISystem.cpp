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
            if (m_Backend->Initialize(window, device, swapChain, debugUIIniFilename))
            {
                m_bInitialized = true;
                ANT_LOG(LogDebugUI, Display, "DebugUI initialized");
                return true;
            }
            ANT_LOG(LogDebugUI, Error, "DebugUI backend failed to initialize");
        }
        catch (const std::exception& exception)
        {
            ANT_LOG(LogDebugUI, Error, "DebugUI backend initialization failed: {}", exception.what());
        }
        catch (...)
        {
            ANT_LOG(LogDebugUI, Error, "DebugUI backend initialization failed");
        }
        m_bInitialized = false;
        m_Backend->Shutdown();
        return false;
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

        const auto registrationCutoff = m_NextRegistrationOrder;
        for (std::size_t index = 0; index < m_Panels.size();)
        {
            const PanelEntry entry = m_Panels[index++];
            if (entry.m_RegistrationOrder >= registrationCutoff)
            {
                continue;
            }
            entry.m_Panel->Draw(panelContext);

            // Callbacks can remove panels (including themselves) or insert higher-priority panels.
            if (index > m_Panels.size() || m_Panels[index - 1].m_Handle != entry.m_Handle)
            {
                const auto next = std::upper_bound(m_Panels.begin(), m_Panels.end(), entry, DrawsBefore);
                index = static_cast<std::size_t>(next - m_Panels.begin());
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
        const PanelEntry entry{
            .m_Handle = handle,
            .m_Panel = &panel,
            .m_Priority = priority,
            .m_RegistrationOrder = m_NextRegistrationOrder++,
        };
        const auto insertion = std::upper_bound(m_Panels.begin(), m_Panels.end(), entry, DrawsBefore);
        m_Panels.insert(insertion, entry);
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

    bool DebugUISystem::DrawsBefore(const PanelEntry& lhs, const PanelEntry& rhs) noexcept
    {
        return lhs.m_Priority != rhs.m_Priority
            ? lhs.m_Priority < rhs.m_Priority
            : lhs.m_RegistrationOrder < rhs.m_RegistrationOrder;
    }
}
