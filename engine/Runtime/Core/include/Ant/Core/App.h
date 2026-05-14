#pragma once

namespace Ant::Core
{
    class App
    {
    public:
        static void ResetTime() noexcept;
        static void UpdateTime() noexcept;

        static double GetCurrentTime() noexcept;
        static double GetLastTime() noexcept;
        static double GetDeltaTime() noexcept;

    private:
        static double s_CurrentTime;
        static double s_LastTime;
        static double s_DeltaTime;
    };
}
