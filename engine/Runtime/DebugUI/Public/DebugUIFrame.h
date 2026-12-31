#pragma once

#include "RHIResource.h"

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
        float m_GridPixelScale = 0;
        float m_GridSpacing = 0;
        float m_GridOpacity = 1;
    };

    struct DebugUIViewportImage
    {
        const Ant::RHI::IRHIShaderResourceView* m_TextureView = nullptr;
        float m_Width = 0.0f;
        float m_Height = 0.0f;
    };

    class IDebugUIImageRenderer
    {
    public:
        virtual ~IDebugUIImageRenderer() = default;
        [[nodiscard]] virtual bool DrawImage(
            const DebugUIViewportImage& image,
            float width,
            float height) = 0;
    };

    struct DebugUIFrameContext
    {
        std::uint64_t m_FrameIndex = 0;
        std::uint32_t m_BackBufferIndex = 0;
        std::string_view m_AdapterName;
        const Ant::Render::SceneRenderStats* m_SceneStats = nullptr;
        DebugUIViewportRect* m_RenderViewport = nullptr;
        DebugUIViewportImage m_RenderViewportImage;
        IDebugUIImageRenderer* m_ImageRenderer = nullptr;
        std::uint64_t m_TexturePages = 0;
        std::uint64_t m_GeometryPages = 0;
        DebugUIViewportImage m_ReferenceImage;
        std::uint64_t m_ReferenceFrame = 0;
    };
}
