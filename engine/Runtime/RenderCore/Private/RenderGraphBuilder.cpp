#include "RenderGraphBuilder.h"

#include <stdexcept>
#include <utility>

namespace Ant::Render
{
    namespace
    {
        template <typename THandle, typename TResource>
        TResource& ResolveHandle(
            THandle handle,
            std::vector<TResource>& resources,
            const char* resourceKind)
        {
            if (!handle.IsValid() || handle.m_Index > resources.size())
            {
                throw std::invalid_argument(std::string("RenderGraph invalid ") + resourceKind + " handle");
            }

            return resources[handle.m_Index - 1u];
        }

        template <typename THandle, typename TResource>
        const TResource& ResolveHandle(
            THandle handle,
            const std::vector<TResource>& resources,
            const char* resourceKind)
        {
            if (!handle.IsValid() || handle.m_Index > resources.size())
            {
                throw std::invalid_argument(std::string("RenderGraph invalid ") + resourceKind + " handle");
            }

            return resources[handle.m_Index - 1u];
        }

        class TextureRenderPassScope final
        {
        public:
            TextureRenderPassScope(
                Ant::RHI::IRHICommandList& commandList,
                const Ant::RHI::TextureRenderPassDesc& desc)
                : m_CommandList(commandList)
            {
                m_CommandList.BeginTextureRenderPass(desc);
                m_bActive = true;
            }

            ~TextureRenderPassScope() noexcept
            {
                if (m_bActive)
                {
                    try
                    {
                        m_CommandList.EndTextureRenderPass();
                    }
                    catch (...)
                    {
                    }
                }
            }

            void End()
            {
                m_CommandList.EndTextureRenderPass();
                m_bActive = false;
            }

        private:
            Ant::RHI::IRHICommandList& m_CommandList;
            bool m_bActive = false;
        };

        class SwapChainRenderPassScope final
        {
        public:
            SwapChainRenderPassScope(
                Ant::RHI::IRHICommandList& commandList,
                Ant::RHI::IRHISwapChain& swapChain,
                const Ant::RHI::SwapChainRenderPassDesc& desc)
                : m_CommandList(commandList)
                , m_SwapChain(swapChain)
            {
                m_CommandList.BeginSwapChainRenderPass(m_SwapChain, desc);
                m_bActive = true;
            }

            ~SwapChainRenderPassScope() noexcept
            {
                if (m_bActive)
                {
                    try
                    {
                        m_CommandList.EndSwapChainRenderPass(m_SwapChain);
                    }
                    catch (...)
                    {
                    }
                }
            }

            void End()
            {
                m_CommandList.EndSwapChainRenderPass(m_SwapChain);
                m_bActive = false;
            }

        private:
            Ant::RHI::IRHICommandList& m_CommandList;
            Ant::RHI::IRHISwapChain& m_SwapChain;
            bool m_bActive = false;
        };
    }

    RenderGraphBuilder::RenderGraphBuilder(std::string name)
        : m_Name(std::move(name))
    {
        if (m_Name.empty())
        {
            throw std::invalid_argument("RenderGraph requires a debug name");
        }
    }

    RenderGraphTextureHandle RenderGraphBuilder::ImportTexture(
        RenderGraphTextureImportDesc desc)
    {
        if (m_bExecuting)
        {
            throw std::logic_error("RenderGraph cannot import resources while executing");
        }
        if (desc.m_Texture == nullptr)
        {
            throw std::invalid_argument("RenderGraph texture import requires a texture");
        }
        if (desc.m_Name.empty())
        {
            desc.m_Name = std::string(desc.m_Texture->GetDebugName());
        }

        TextureResource resource;
        resource.m_CurrentAccess = desc.m_InitialAccess;
        resource.m_Desc = std::move(desc);
        m_Textures.push_back(std::move(resource));
        return RenderGraphTextureHandle{
            .m_Index = static_cast<std::uint32_t>(m_Textures.size()),
        };
    }

    RenderGraphSwapChainHandle RenderGraphBuilder::ImportSwapChain(
        RenderGraphSwapChainImportDesc desc)
    {
        if (m_bExecuting)
        {
            throw std::logic_error("RenderGraph cannot import resources while executing");
        }
        if (desc.m_SwapChain == nullptr)
        {
            throw std::invalid_argument("RenderGraph swap-chain import requires a swap chain");
        }
        if (desc.m_Name.empty())
        {
            desc.m_Name = "SwapChain";
        }

        m_SwapChains.push_back(SwapChainResource{.m_Desc = std::move(desc)});
        return RenderGraphSwapChainHandle{
            .m_Index = static_cast<std::uint32_t>(m_SwapChains.size()),
        };
    }

    void RenderGraphBuilder::AddRasterPass(
        RenderGraphRasterPassDesc desc,
        RenderGraphPassExecute execute)
    {
        if (m_bExecuting)
        {
            throw std::logic_error("RenderGraph cannot add passes while executing");
        }
        if (!desc.m_bEnabled)
        {
            return;
        }
        if (desc.m_Name.empty())
        {
            throw std::invalid_argument("RenderGraph raster pass requires a name");
        }
        if (!execute)
        {
            throw std::invalid_argument("RenderGraph raster pass requires an execute callback");
        }

        const bool bHasColorTarget = desc.m_ColorTarget.IsValid();
        const bool bHasSwapChainTarget = desc.m_SwapChainTarget.IsValid();
        if (bHasColorTarget == bHasSwapChainTarget)
        {
            throw std::invalid_argument("RenderGraph raster pass requires exactly one color target");
        }

        const Ant::RHI::IRHITexture* colorTexture = nullptr;
        if (bHasColorTarget)
        {
            colorTexture = ResolveTexture(desc.m_ColorTarget).m_Desc.m_Texture;
            if (!Ant::RHI::HasTextureUsage(colorTexture->GetDesc().m_Usage, Ant::RHI::TextureUsage::RenderTarget))
            {
                throw std::invalid_argument("RenderGraph color target requires render-target usage");
            }
        }
        if (bHasSwapChainTarget)
        {
            (void)ResolveSwapChain(desc.m_SwapChainTarget);
        }
        for (RenderGraphTextureHandle readTexture : desc.m_ReadTextures)
        {
            const auto* texture = ResolveTexture(readTexture).m_Desc.m_Texture;
            if (texture == colorTexture)
            {
                throw std::invalid_argument("RenderGraph raster pass cannot sample its own color target");
            }
            if (!Ant::RHI::HasTextureUsage(texture->GetDesc().m_Usage, Ant::RHI::TextureUsage::ShaderResource))
            {
                throw std::invalid_argument("RenderGraph sampled texture requires shader-resource usage");
            }
        }

        m_Passes.push_back(RasterPass{
            .m_Desc = std::move(desc),
            .m_Execute = std::move(execute),
        });
    }

    void RenderGraphBuilder::Execute(Ant::RHI::IRHICommandList& commandList)
    {
        if (m_bExecuting)
        {
            throw std::logic_error("RenderGraph cannot be executed recursively");
        }

        struct ExecuteGuard
        {
            bool& m_Flag;
            explicit ExecuteGuard(bool& flag) noexcept
                : m_Flag(flag)
            {
                m_Flag = true;
            }
            ~ExecuteGuard() { m_Flag = false; }
        } guard(m_bExecuting);

        for (RasterPass& pass : m_Passes)
        {
            for (RenderGraphTextureHandle readTexture : pass.m_Desc.m_ReadTextures)
            {
                TransitionTexture(
                    commandList,
                    ResolveTexture(readTexture),
                    Ant::RHI::ResourceAccess::ShaderResource);
            }

            if (pass.m_Desc.m_ColorTarget.IsValid())
            {
                TextureResource& colorTarget = ResolveTexture(pass.m_Desc.m_ColorTarget);
                TransitionTexture(
                    commandList,
                    colorTarget,
                    Ant::RHI::ResourceAccess::RenderTarget);

                Ant::RHI::TextureRenderPassDesc texturePass;
                texturePass.m_ColorTarget = colorTarget.m_Desc.m_Texture;
                texturePass.m_ColorClear = pass.m_Desc.m_ColorClear;
                texturePass.m_DepthAttachment = pass.m_Desc.m_DepthAttachment;
                texturePass.m_Viewport = pass.m_Desc.m_Viewport;
                TextureRenderPassScope renderPassScope(commandList, texturePass);
                pass.m_Execute(commandList);
                renderPassScope.End();
            }
            else
            {
                SwapChainResource& swapChain = ResolveSwapChain(pass.m_Desc.m_SwapChainTarget);
                Ant::RHI::SwapChainRenderPassDesc swapChainPass;
                swapChainPass.m_ColorClear = pass.m_Desc.m_ColorClear;
                swapChainPass.m_DepthAttachment = pass.m_Desc.m_DepthAttachment;
                swapChainPass.m_Viewport = pass.m_Desc.m_Viewport;
                SwapChainRenderPassScope renderPassScope(
                    commandList,
                    *swapChain.m_Desc.m_SwapChain,
                    swapChainPass);
                pass.m_Execute(commandList);
                renderPassScope.End();
            }
        }

        for (TextureResource& texture : m_Textures)
        {
            if (texture.m_Desc.m_FinalAccess != Ant::RHI::ResourceAccess::Unknown)
            {
                TransitionTexture(commandList, texture, texture.m_Desc.m_FinalAccess);
            }
        }
    }

    const std::string& RenderGraphBuilder::GetName() const noexcept
    {
        return m_Name;
    }

    std::size_t RenderGraphBuilder::GetPassCount() const noexcept
    {
        return m_Passes.size();
    }

    RenderGraphBuilder::TextureResource& RenderGraphBuilder::ResolveTexture(
        RenderGraphTextureHandle handle)
    {
        return ResolveHandle(handle, m_Textures, "texture");
    }

    const RenderGraphBuilder::TextureResource& RenderGraphBuilder::ResolveTexture(
        RenderGraphTextureHandle handle) const
    {
        return ResolveHandle(handle, m_Textures, "texture");
    }

    RenderGraphBuilder::SwapChainResource& RenderGraphBuilder::ResolveSwapChain(
        RenderGraphSwapChainHandle handle)
    {
        return ResolveHandle(handle, m_SwapChains, "swap-chain");
    }

    const RenderGraphBuilder::SwapChainResource& RenderGraphBuilder::ResolveSwapChain(
        RenderGraphSwapChainHandle handle) const
    {
        return ResolveHandle(handle, m_SwapChains, "swap-chain");
    }

    void RenderGraphBuilder::TransitionTexture(
        Ant::RHI::IRHICommandList& commandList,
        TextureResource& resource,
        Ant::RHI::ResourceAccess after)
    {
        // EndTextureRenderPass can transition a sampled attachment back to shader-resource access.
        const auto reportedAccess = resource.m_Desc.m_Texture->GetCurrentAccess();
        if (reportedAccess != Ant::RHI::ResourceAccess::Unknown)
        {
            resource.m_CurrentAccess = reportedAccess;
        }
        if (after == Ant::RHI::ResourceAccess::Unknown ||
            resource.m_CurrentAccess == after)
        {
            return;
        }

        commandList.Transition(Ant::RHI::ResourceTransitionDesc{
            .m_Resource = resource.m_Desc.m_Texture,
            .m_Before = resource.m_CurrentAccess,
            .m_After = after,
        });
        resource.m_CurrentAccess = after;
    }
}
