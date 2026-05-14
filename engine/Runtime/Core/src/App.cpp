#include <Ant/Core/App.h>

#include <Ant/Core/Time.h>

namespace Ant::Core
{
    double App::s_CurrentTime = 0.0;
    double App::s_LastTime = 0.0;
    double App::s_DeltaTime = 0.0;

    void App::ResetTime() noexcept
    {
        s_CurrentTime = PlatformTime::Seconds();
        s_LastTime = s_CurrentTime;
        s_DeltaTime = 0.0;
    }

    void App::UpdateTime() noexcept
    {
        s_LastTime = s_CurrentTime;
        s_CurrentTime = PlatformTime::Seconds();
        s_DeltaTime = s_CurrentTime - s_LastTime;
    }

    double App::GetCurrentTime() noexcept
    {
        return s_CurrentTime;
    }

    double App::GetLastTime() noexcept
    {
        return s_LastTime;
    }

    double App::GetDeltaTime() noexcept
    {
        return s_DeltaTime;
    }
}
