#include <Ant/Application/EngineLoop.h>
#include <Ant/Core/Log.h>
#include <Ant/Core/Version.h>
#include <Ant/Math/Vector.h>

#include <string_view>

ANT_DEFINE_LOG_CATEGORY_STATIC(LogSandbox, Log, VeryVerbose);

namespace
{
    bool HasArgument(int argc, char** argv, std::string_view argument)
    {
        for (int index = 1; index < argc; ++index)
        {
            if (std::string_view(argv[index]) == argument)
            {
                return true;
            }
        }

        return false;
    }

    class SandboxListener final : public Ant::Application::IEngineLoopListener
    {
    public:
        void OnInit(Ant::Application::EngineLoop&) override
        {
            const Ant::Math::Vector3 left(1.0f, 2.0f, 3.0f);
            const Ant::Math::Vector3 right(4.0f, 5.0f, 6.0f);

            ANT_LOG(
                LogSandbox,
                Display,
                "{} {}",
                Ant::Core::GetEngineName(),
                Ant::Core::GetEngineVersion());
            ANT_LOG(LogSandbox, Display, "Vector3 dot: {}", left.Dot(right));
        }
    };
}

int main(int argc, char** argv)
{
    SandboxListener listener;

    Ant::Application::EngineLoopDesc desc;
    desc.m_MainWindowDesc.m_Title = "AntEngine Sandbox";
    desc.m_MainWindowDesc.m_Width = 1280;
    desc.m_MainWindowDesc.m_Height = 720;
    desc.m_Listener = &listener;
    desc.m_MaxFrames = HasArgument(argc, argv, "--smoke") ? 3u : 0u;

    Ant::Application::EngineLoop engineLoop;
    return engineLoop.Run(desc);
}
