#include <Ant/Application/Application.h>

#if defined(_WIN32)
#include "Windows/WindowsApplication.h"
#endif

#include <memory>

namespace Ant::Application
{
    std::unique_ptr<IApplication> CreateApplication()
    {
#if defined(_WIN32)
        return std::make_unique<WindowsApplication>();
#else
        return nullptr;
#endif
    }
}
