#include "AntEditorListener.h"
#include "AntEditorRunMode.h"
#include "EngineLoop.h"

#include <exception>
#include <iostream>

#if defined(_WIN32)
#include "D3D12RHI.h"
#endif
#include "NullRHI.h"

int main(int argc, char** argv)
{
    try
    {
#if defined(_WIN32)
        Ant::D3D12::RegisterD3D12Backend();
#endif
        Ant::NullRHI::RegisterNullBackend();

        const Ant::Editor::AntEditorRunMode runMode =
            Ant::Editor::ResolveAntEditorRunMode(argc, argv);
        Ant::Editor::AntEditorListener listener(runMode);

        Ant::Application::EngineLoopDesc desc;
        desc.m_MainWindowDesc.m_Title = "AntEditor";
        desc.m_MainWindowDesc.m_Width = 1280;
        desc.m_MainWindowDesc.m_Height = 720;
        desc.m_Listener = &listener;
        desc.m_MaxFrames = runMode.m_MaxFrames;

        Ant::Application::EngineLoop engineLoop;
        const int result = engineLoop.Run(desc);
        if (listener.DidRenderInitializationFail())
        {
            return 1;
        }

        return result;
    }
    catch (const std::exception& exception)
    {
        std::cerr << "[Error][LogAntEditor] Unhandled exception: " << exception.what() << '\n';
        return 1;
    }
}
