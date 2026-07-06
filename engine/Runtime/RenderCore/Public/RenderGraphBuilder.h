#pragma once

#include "RenderGraphPass.h"

#include <string>
#include <vector>

namespace Ant::Render
{
    class RenderGraphBuilder final
    {
    public:
        explicit RenderGraphBuilder(std::string name);

        [[nodiscard]] RenderGraphTextureHandle ImportTexture(
            RenderGraphTextureImportDesc desc);
        [[nodiscard]] RenderGraphSwapChainHandle ImportSwapChain(
            RenderGraphSwapChainImportDesc desc);

        void AddRasterPass(
            RenderGraphRasterPassDesc desc,
            RenderGraphPassExecute execute);
        void Execute(Ant::RHI::IRHICommandList& commandList);

        [[nodiscard]] const std::string& GetName() const noexcept;
        [[nodiscard]] std::size_t GetPassCount() const noexcept;

    private:
        struct TextureResource
        {
            RenderGraphTextureImportDesc m_Desc;
            Ant::RHI::ResourceAccess m_CurrentAccess = Ant::RHI::ResourceAccess::Unknown;
        };

        struct SwapChainResource
        {
            RenderGraphSwapChainImportDesc m_Desc;
        };

        struct RasterPass
        {
            RenderGraphRasterPassDesc m_Desc;
            RenderGraphPassExecute m_Execute;
        };

        [[nodiscard]] TextureResource& ResolveTexture(RenderGraphTextureHandle handle);
        [[nodiscard]] const TextureResource& ResolveTexture(RenderGraphTextureHandle handle) const;
        [[nodiscard]] SwapChainResource& ResolveSwapChain(RenderGraphSwapChainHandle handle);
        [[nodiscard]] const SwapChainResource& ResolveSwapChain(RenderGraphSwapChainHandle handle) const;
        void TransitionTexture(
            Ant::RHI::IRHICommandList& commandList,
            TextureResource& resource,
            Ant::RHI::ResourceAccess after);

        std::string m_Name;
        std::vector<TextureResource> m_Textures;
        std::vector<SwapChainResource> m_SwapChains;
        std::vector<RasterPass> m_Passes;
        bool m_bExecuting = false;
    };
}

