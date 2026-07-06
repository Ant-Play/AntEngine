#pragma once

#include "DebugUIFrame.h"

#include <string_view>

namespace Ant::DebugUI
{
    class IDebugUIPanel
    {
    public:
        virtual ~IDebugUIPanel() = default;
        virtual std::string_view GetName() const noexcept = 0;
        virtual void Draw(const DebugUIFrameContext& context) = 0;
    };
}
