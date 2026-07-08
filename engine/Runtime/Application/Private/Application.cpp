#include "Application.h"

#if defined(_WIN32)
#include "Windows/WindowsApplication.h"
#endif

#include "Templates/UniquePtr.h"

namespace Ant::Application
{
    Ant::UniquePtr<IApplication> CreateApplication()
    {
#if defined(_WIN32)
        return Ant::MakeUnique<WindowsApplication>();
#else
        return nullptr;
#endif
    }
}
