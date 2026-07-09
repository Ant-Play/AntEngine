#include "DebugUISystem.h"
#include "Templates/UniquePtr.h"

#if defined(_WIN32)
#include "D3D12RHI.h"
#endif

namespace Ant::DebugUI
{
    namespace
    {
#if defined(_WIN32)
        class D3D12DebugUIBackend final : public IDebugUIBackend
        {
        public:
            bool Initialize(
                Ant::Application::IWindow& window,
                Ant::RHI::IRHIDevice& device,
                Ant::RHI::IRHISwapChain& swapChain,
                std::string_view debugUIIniFilename) override
            {
                m_Bridge = Ant::D3D12::GetImGuiD3D12Bridge(device);
                return m_Bridge != nullptr &&
                    m_Bridge->InitializeImGui(
                        window.GetNativeHandle(),
                        swapChain,
                        debugUIIniFilename);
            }

            void BeginFrame() override
            {
                if (m_Bridge != nullptr)
                {
                    m_Bridge->BeginImGuiFrame();
                }
            }

            void EndFrame() override
            {
                if (m_Bridge != nullptr)
                {
                    m_Bridge->EndImGuiFrame();
                }
            }

            void Render(Ant::RHI::IRHICommandList& commandList) override
            {
                if (m_Bridge != nullptr)
                {
                    m_Bridge->RenderImGui(commandList);
                }
            }

            bool DrawImage(
                const Ant::DebugUI::DebugUIViewportImage& image,
                float width,
                float height) override
            {
                return m_Bridge != nullptr &&
                    image.m_TextureView != nullptr &&
                    m_Bridge->DrawImGuiImage(*image.m_TextureView, width, height);
            }

            bool ProcessRawWindowMessage(
                void* nativeWindowHandle,
                std::uint32_t message,
                std::uintptr_t wParam,
                std::intptr_t lParam,
                std::intptr_t& outResult) override
            {
                return m_Bridge != nullptr &&
                    m_Bridge->ProcessImGuiWindowMessage(
                        nativeWindowHandle,
                        message,
                        wParam,
                        lParam,
                        outResult);
            }

            void Shutdown() override
            {
                if (m_Bridge != nullptr)
                {
                    m_Bridge->ShutdownImGui();
                    m_Bridge = nullptr;
                }
            }

        private:
            Ant::D3D12::IImGuiD3D12Bridge* m_Bridge = nullptr;
        };
#endif
    }

    Ant::UniquePtr<IDebugUIBackend> CreateD3D12DebugUIBackend()
    {
#if defined(_WIN32)
        return Ant::MakeUnique<D3D12DebugUIBackend>();
#else
        return nullptr;
#endif
    }
}
