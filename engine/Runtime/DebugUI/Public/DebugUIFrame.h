#pragma once

#include <cstdint>
#include <string_view>

namespace Ant::Render
{
    struct SceneRenderStats;
}

namespace Ant::DebugUI
{
    struct DebugUIViewportRect
    {
        float m_X = 0.0f;
        float m_Y = 0.0f;
        float m_Width = 0.0f;
        float m_Height = 0.0f;
        bool m_bValid = false;
    };

    struct DebugUIViewportImage
    {
        std::uintptr_t m_TextureId = 0;
        float m_Width = 0.0f;
        float m_Height = 0.0f;
    };

    struct DebugUIFrameContext
    {
        std::uint64_t m_FrameIndex = 0;
        std::uint32_t m_BackBufferIndex = 0;
        std::string_view m_AdapterName;
        const Ant::Render::SceneRenderStats* m_SceneStats = nullptr;
        DebugUIViewportRect* m_RenderViewport = nullptr;
        DebugUIViewportImage m_RenderViewportImage;
    };
}
