#pragma once

#include "RenderGraphResource.h"

#include <functional>
#include <string>
#include <vector>

namespace Ant::Render
{
    struct RenderGraphRasterPassDesc
    {
        std::string m_Name;
        RenderGraphTextureHandle m_ColorTarget;
        RenderGraphSwapChainHandle m_SwapChainTarget;
        std::vector<RenderGraphTextureHandle> m_ReadTextures;
        Ant::RHI::ClearColor m_ColorClear;
        Ant::RHI::DepthAttachmentDesc m_DepthAttachment;
        Ant::RHI::ViewportDesc m_Viewport;
        bool m_bEnabled = true;
    };

    using RenderGraphPassExecute = std::function<void(Ant::RHI::IRHICommandList&)>;
}

