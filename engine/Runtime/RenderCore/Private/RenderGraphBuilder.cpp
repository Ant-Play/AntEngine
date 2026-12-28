#include "RenderGraphBuilder.h"
#include <chrono>
#include "Serialization/Json.h"

#include <algorithm>
#include <atomic>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace Ant::Render
{
    namespace
    {
        using namespace Ant::RHI;

        std::uint64_t AllocateGraphOwner()
        {
            static std::atomic_uint64_t nextOwner{1};
            auto owner = nextOwner.load(std::memory_order_relaxed);
            do
            {
                if (owner == std::numeric_limits<std::uint64_t>::max())
                {
                    throw std::overflow_error("RenderGraph owner identities exhausted");
                }
            } while (!nextOwner.compare_exchange_weak(owner, owner + 1, std::memory_order_relaxed));
            return owner;
        }

        const char* AccessName(ResourceAccess access)
        {
            switch (access)
            {
            case ResourceAccess::Present: return "Present";
            case ResourceAccess::RenderTarget: return "RenderTarget";
            case ResourceAccess::DepthWrite: return "DepthWrite";
            case ResourceAccess::ShaderResource: return "ShaderResource";
            case ResourceAccess::VertexOrIndexBuffer: return "VertexOrIndexBuffer";
            case ResourceAccess::CopySource: return "CopySource";
            case ResourceAccess::CopyDest: return "CopyDest";
            case ResourceAccess::UnorderedAccess: return "UnorderedAccess";
            case ResourceAccess::IndirectArgument: return "IndirectArgument";
            default: return "Unknown";
            }
        }

        bool IsTextureAccess(TextureUsage usage, ResourceAccess access)
        {
            switch (access)
            {
            case ResourceAccess::RenderTarget: return HasTextureUsage(usage, TextureUsage::RenderTarget);
            case ResourceAccess::ShaderResource: return HasTextureUsage(usage, TextureUsage::ShaderResource);
            case ResourceAccess::UnorderedAccess: return HasTextureUsage(usage, TextureUsage::UnorderedAccess);
            case ResourceAccess::DepthWrite: return HasTextureUsage(usage, TextureUsage::DepthStencil);
            case ResourceAccess::CopySource:
            case ResourceAccess::CopyDest:
            case ResourceAccess::Unknown: return true;
            default: return false;
            }
        }

        bool IsBufferAccess(BufferUsage usage, ResourceAccess access)
        {
            switch (access)
            {
            case ResourceAccess::VertexOrIndexBuffer: return usage == BufferUsage::Vertex || usage == BufferUsage::Index;
            case ResourceAccess::ShaderResource: return usage == BufferUsage::Uniform || usage == BufferUsage::Storage;
            case ResourceAccess::CopySource: return usage != BufferUsage::HostRead;
            case ResourceAccess::CopyDest: return usage != BufferUsage::Uniform;
            case ResourceAccess::UnorderedAccess:
            case ResourceAccess::IndirectArgument: return usage == BufferUsage::Storage;
            case ResourceAccess::Unknown: return true;
            default: return false;
            }
        }

        bool IsRangeValid(std::uint64_t offset, std::uint64_t size, std::uint64_t capacity)
        {
            return offset <= capacity && size <= capacity - offset;
        }

        template <typename TExecute, typename TEnd>
        void WithRenderPass(TExecute execute, TEnd end)
        {
            try
            {
                execute();
            }
            catch (...)
            {
                try { end(); } catch (...) {}
                throw;
            }
            end();
        }
    }

    RenderGraphBuilder::RenderGraphBuilder(std::string name, RenderGraphTransientPool* transientPool)
        : m_Name(std::move(name)), m_TransientPool(transientPool), m_Owner(AllocateGraphOwner())
    {
        if (m_Name.empty())
        {
            throw std::invalid_argument("RenderGraph requires a debug name");
        }
    }

    template <RenderGraphResourceKind Kind>
    std::size_t RenderGraphBuilder::Resolve(RenderGraphHandle<Kind> handle) const
    {
        if (!handle.IsValid() || handle.m_Owner != m_Owner || handle.m_Epoch != m_Epoch ||
            handle.m_Index > m_Resources.size())
        {
            throw std::invalid_argument("RenderGraph resource handle belongs to a different builder or execution");
        }
        const auto index = static_cast<std::size_t>(handle.m_Index - 1);
        const auto& resource = m_Resources[index];
        if (resource.m_Kind != Kind || resource.m_Generation != handle.m_Generation)
        {
            throw std::invalid_argument("RenderGraph resource handle has the wrong kind or generation");
        }
        return index;
    }

    template <RenderGraphResourceKind Kind>
    RenderGraphHandle<Kind> RenderGraphBuilder::MakeHandle(std::size_t index) const
    {
        return RenderGraphHandle<Kind>(static_cast<std::uint32_t>(index + 1), m_Owner, m_Epoch);
    }

    void RenderGraphBuilder::RequireMutable() const
    {
        if (m_bExecuting || m_bExecuted)
        {
            throw std::logic_error("RenderGraph requires a fresh execution epoch");
        }
    }

    void RenderGraphBuilder::Reset()
    {
        if (m_bExecuting)
        {
            throw std::logic_error("RenderGraph cannot reset while executing");
        }
        if (m_Epoch == std::numeric_limits<std::uint64_t>::max())
        {
            throw std::overflow_error("RenderGraph execution epochs exhausted");
        }
        m_Trace = nullptr;
        m_Resources.clear();
        m_Passes.clear();
        m_Placements.clear();
        m_ResourceSlots.clear();
        m_SwapChainSlots.clear();
        ++m_Epoch;
        m_bExecuted = false;
    }

    std::size_t RenderGraphBuilder::ImportResource(Resource resource)
    {
        RequireMutable();
        if (resource.m_UploadDependency.m_FenceValue != 0 &&
            (resource.m_Resource == nullptr ||
             resource.m_Resource->GetUploadDependency() != resource.m_UploadDependency))
        {
            throw std::invalid_argument("RenderGraph upload dependency does not belong to the imported resource");
        }

        auto existingIndex = NoPass;
        if (resource.m_Resource != nullptr)
        {
            if (const auto current = m_ResourceSlots.find(resource.m_Resource); current != m_ResourceSlots.end())
            {
                existingIndex = current->second;
            }
        }
        else if (resource.m_SwapChain != nullptr)
        {
            if (const auto current = m_SwapChainSlots.find(resource.m_SwapChain); current != m_SwapChainSlots.end())
            {
                existingIndex = current->second;
            }
        }
        if (existingIndex != NoPass)
        {
            auto& existing = m_Resources[existingIndex];
            if (existing.m_InitialAccess != resource.m_InitialAccess ||
                (existing.m_FinalAccess != resource.m_FinalAccess &&
                 existing.m_FinalAccess != ResourceAccess::Unknown &&
                 resource.m_FinalAccess != ResourceAccess::Unknown))
            {
                throw std::invalid_argument("RenderGraph duplicate import has conflicting access");
            }
            if (resource.m_FinalAccess != ResourceAccess::Unknown)
            {
                existing.m_FinalAccess = resource.m_FinalAccess;
            }
            if (resource.m_UploadDependency.m_FenceValue != 0)
            {
                existing.m_UploadDependency = resource.m_UploadDependency;
            }
            return existingIndex;
        }
        if (m_Resources.size() >= std::numeric_limits<std::uint32_t>::max())
        {
            throw std::overflow_error("RenderGraph resource slots exhausted");
        }
        // One native import can be referenced by hundreds of sections or
        // tiles. Copy the descriptor and its debug string only on first use.
        if (resource.m_Resource && resource.m_Kind == RenderGraphResourceKind::Texture)
        {
            resource.m_TextureDesc = static_cast<IRHITexture*>(resource.m_Resource)->GetDesc();
            if (resource.m_Name.empty()) resource.m_Name = resource.m_TextureDesc.m_DebugName;
        }
        else if (resource.m_Resource && resource.m_Kind == RenderGraphResourceKind::Buffer)
        {
            resource.m_BufferDesc = static_cast<IRHIBuffer*>(resource.m_Resource)->GetDesc();
            if (resource.m_Name.empty()) resource.m_Name = resource.m_BufferDesc.m_DebugName;
        }
        const auto index = m_Resources.size();
        m_Resources.push_back(std::move(resource));
        try
        {
            const auto& stored = m_Resources.back();
            if (stored.m_Resource != nullptr)
            {
                m_ResourceSlots.emplace(stored.m_Resource, index);
            }
            else if (stored.m_SwapChain != nullptr)
            {
                m_SwapChainSlots.emplace(stored.m_SwapChain, index);
            }
        }
        catch (...)
        {
            m_Resources.pop_back();
            throw;
        }
        return index;
    }

    RenderGraphTextureHandle RenderGraphBuilder::ImportTexture(RenderGraphTextureImportDesc desc)
    {
        if (desc.m_Texture == nullptr)
        {
            throw std::invalid_argument("RenderGraph texture import requires a texture");
        }
        const TextureDesc& textureDesc = desc.m_Texture->GetDesc();
        if (desc.m_InitialAccess == ResourceAccess::Unknown)
        {
            desc.m_InitialAccess = desc.m_Texture->GetCurrentAccess();
        }
        if (!IsTextureAccess(textureDesc.m_Usage, desc.m_InitialAccess) ||
            !IsTextureAccess(textureDesc.m_Usage, desc.m_FinalAccess))
        {
            throw std::invalid_argument("RenderGraph texture access is incompatible with its usage");
        }
        Resource imported;
        imported.m_Kind = RenderGraphResourceKind::Texture;
        imported.m_Name = std::move(desc.m_Name);
        imported.m_Resource = desc.m_Texture;
        imported.m_InitialAccess = desc.m_InitialAccess;
        imported.m_FinalAccess = desc.m_FinalAccess;
        imported.m_UploadDependency = desc.m_UploadDependency;
        const auto index = ImportResource(std::move(imported));
        return MakeHandle<RenderGraphResourceKind::Texture>(index);
    }

    RenderGraphBufferHandle RenderGraphBuilder::ImportBuffer(RenderGraphBufferImportDesc desc)
    {
        if (desc.m_Buffer == nullptr)
        {
            throw std::invalid_argument("RenderGraph buffer import requires a buffer");
        }
        const BufferDesc& bufferDesc = desc.m_Buffer->GetDesc();
        if (desc.m_InitialAccess == ResourceAccess::Unknown)
        {
            desc.m_InitialAccess = desc.m_Buffer->GetCurrentAccess();
        }
        if (!IsBufferAccess(bufferDesc.m_Usage, desc.m_InitialAccess) ||
            !IsBufferAccess(bufferDesc.m_Usage, desc.m_FinalAccess))
        {
            throw std::invalid_argument("RenderGraph buffer access is incompatible with its usage");
        }
        Resource imported;
        imported.m_Kind = RenderGraphResourceKind::Buffer;
        imported.m_Name = std::move(desc.m_Name);
        imported.m_Resource = desc.m_Buffer;
        imported.m_InitialAccess = desc.m_InitialAccess;
        imported.m_FinalAccess = desc.m_FinalAccess;
        imported.m_UploadDependency = desc.m_UploadDependency;
        const auto index = ImportResource(std::move(imported));
        return MakeHandle<RenderGraphResourceKind::Buffer>(index);
    }

    RenderGraphSwapChainHandle RenderGraphBuilder::ImportSwapChain(RenderGraphSwapChainImportDesc desc)
    {
        if (desc.m_SwapChain == nullptr)
        {
            throw std::invalid_argument("RenderGraph swap-chain import requires a swap chain");
        }
        Resource imported;
        imported.m_Kind = RenderGraphResourceKind::SwapChain;
        imported.m_Name = std::move(desc.m_Name);
        if (imported.m_Name.empty())
            imported.m_Name = "SwapChain";
        imported.m_SwapChain = desc.m_SwapChain;
        imported.m_InitialAccess = ResourceAccess::Present;
        imported.m_FinalAccess = ResourceAccess::Present;
        const auto index = ImportResource(std::move(imported));
        return MakeHandle<RenderGraphResourceKind::SwapChain>(index);
    }

    RenderGraphTextureHandle RenderGraphBuilder::CreateTexture(TextureDesc desc)
    {
        if (desc.m_Width == 0 || desc.m_Height == 0 || desc.m_Format == Format::Unknown ||
            desc.m_Usage == TextureUsage::None)
        {
            throw std::invalid_argument("RenderGraph transient texture has an invalid descriptor");
        }
        if (desc.m_DebugName.empty())
        {
            desc.m_DebugName = "TransientTexture";
        }
        const auto index = ImportResource(Resource{
            .m_Kind = RenderGraphResourceKind::Texture,
            .m_Name = desc.m_DebugName,
            .m_TextureDesc = std::move(desc),
            .m_bTransient = true,
        });
        return MakeHandle<RenderGraphResourceKind::Texture>(index);
    }

    RenderGraphBufferHandle RenderGraphBuilder::CreateBuffer(BufferDesc desc)
    {
        if (desc.m_SizeInBytes == 0 || desc.m_Usage == BufferUsage::Unknown)
        {
            throw std::invalid_argument("RenderGraph transient buffer has an invalid descriptor");
        }
        if (desc.m_DebugName.empty())
        {
            desc.m_DebugName = "TransientBuffer";
        }
        const auto index = ImportResource(Resource{
            .m_Kind = RenderGraphResourceKind::Buffer,
            .m_Name = desc.m_DebugName,
            .m_BufferDesc = std::move(desc),
            .m_bTransient = true,
        });
        return MakeHandle<RenderGraphResourceKind::Buffer>(index);
    }

    void RenderGraphBuilder::AddRasterPass(RenderGraphRasterPassDesc desc, RenderGraphPassExecute execute)
    {
        AddExternalRasterPass(std::move(desc), std::move(execute), {});
    }

    std::uint64_t RenderGraphBuilder::GetResourceExtent(std::size_t resource) const noexcept
    {
        const auto& entry = m_Resources[resource];
        if (entry.m_Kind == RenderGraphResourceKind::Buffer) return entry.m_BufferDesc.m_SizeInBytes;
        if (entry.m_Kind == RenderGraphResourceKind::Texture) return entry.m_TextureDesc.m_MipLevels;
        return 1;
    }

    void RenderGraphBuilder::AddDeclaredUse(Pass& pass, ResourceUse use) const
    {
        const auto extent = GetResourceExtent(use.m_Resource);
        if (use.m_End == 0) use.m_End = extent;
        auto& heads = pass.m_FirstUseByResource;
        if (heads.empty() && pass.m_Uses.size() == 16)
        {
            heads.resize(m_Resources.size(), NoPass);
            for (std::size_t i = pass.m_Uses.size(); i > 0; --i)
            {
                auto& previous = pass.m_Uses[i - 1];
                previous.m_NextUse = heads[previous.m_Resource];
                heads[previous.m_Resource] = i - 1;
            }
        }
        const bool indexed = !heads.empty();
        std::size_t previous = NoPass;
        for (std::size_t i = indexed ? heads[use.m_Resource] : 0; i < pass.m_Uses.size();
             i = indexed ? pass.m_Uses[i].m_NextUse : i + 1)
        {
            const auto& other = pass.m_Uses[i];
            if (other.m_Resource != use.m_Resource) continue;
            previous = i;
            const bool overlaps = use.m_Begin < other.m_End && other.m_Begin < use.m_End;
            const bool wholeBufferState = m_Resources[use.m_Resource].m_Kind == RenderGraphResourceKind::Buffer;
            if ((overlaps && (use.m_bWrites || other.m_bWrites)) ||
                ((overlaps || wholeBufferState) && use.m_Access != other.m_Access))
            {
                throw std::invalid_argument("RenderGraph pass " + pass.GetName() + " has conflicting access to " +
                    m_Resources[use.m_Resource].m_Name + " range [" + std::to_string(use.m_Begin) + ", " +
                    std::to_string(use.m_End) + ") against [" + std::to_string(other.m_Begin) + ", " +
                    std::to_string(other.m_End) + ")");
            }
            if (!use.m_bWrites && other.m_Begin <= use.m_Begin && other.m_End >= use.m_End)
                return;
        }
        const auto slot = pass.m_Uses.size();
        pass.m_Uses.push_back(use);
        if (indexed)
        {
            if (previous == NoPass) heads[use.m_Resource] = slot;
            else pass.m_Uses[previous].m_NextUse = slot;
        }
    }

    void RenderGraphBuilder::AddRangedUses(Pass& pass, std::span<const RenderGraphTextureUse> textures,
        std::span<const RenderGraphBufferUse> buffers, bool raster) const
    {
        for (const auto& use : textures)
        {
            const auto index = Resolve(use.m_Texture);
            const auto& resource = m_Resources[index];
            const auto count = GetMipRangeCount(use.m_Range, resource.m_TextureDesc.m_MipLevels);
            const bool read = use.m_bReadBeforeWrite || use.m_Access == ResourceAccess::ShaderResource ||
                (!raster && use.m_Access == ResourceAccess::CopySource);
            const bool write = use.m_Access == ResourceAccess::UnorderedAccess || (!raster && use.m_Access == ResourceAccess::CopyDest);
            if (!count || (!read && !write) || (use.m_bReadBeforeWrite && use.m_Access != ResourceAccess::UnorderedAccess) ||
                !IsTextureAccess(resource.m_TextureDesc.m_Usage, use.m_Access))
                throw std::invalid_argument("RenderGraph pass " + pass.GetName() + " declares invalid texture mips or usage for " + resource.m_Name);
            AddDeclaredUse(pass, {index, use.m_Access, read, write, false,
                                 use.m_Range.m_FirstMip, use.m_Range.m_FirstMip + count});
        }
        for (const auto& use : buffers)
        {
            const auto index = Resolve(use.m_Buffer);
            const auto& resource = m_Resources[index];
            const auto size = GetBufferRangeSize(use.m_Range, resource.m_BufferDesc.m_SizeInBytes);
            const bool read = use.m_bReadBeforeWrite || use.m_Access == ResourceAccess::ShaderResource ||
                (raster && (use.m_Access == ResourceAccess::IndirectArgument || use.m_Access == ResourceAccess::VertexOrIndexBuffer)) ||
                (!raster && use.m_Access == ResourceAccess::CopySource);
            const bool write = use.m_Access == ResourceAccess::UnorderedAccess || (!raster && use.m_Access == ResourceAccess::CopyDest);
            if (!size || (!read && !write) || (use.m_bReadBeforeWrite && use.m_Access != ResourceAccess::UnorderedAccess) ||
                !IsBufferAccess(resource.m_BufferDesc.m_Usage, use.m_Access))
                throw std::invalid_argument("RenderGraph pass " + pass.GetName() + " declares invalid buffer bytes or usage for " + resource.m_Name);
            AddDeclaredUse(pass, {index, use.m_Access, read, write, false, use.m_Range.m_Offset, use.m_Range.m_Offset + size});
        }
    }

    void RenderGraphBuilder::AddExternalRasterPass(
        RenderGraphRasterPassDesc desc, RenderGraphPassExecute draw, RenderGraphExternalRasterExecute external)
    {
        RequireMutable();
        if (!desc.m_bEnabled)
        {
            return;
        }
        const bool hasColor = desc.m_ColorTarget.IsValid();
        const bool hasSwap = desc.m_SwapChainTarget.IsValid();
        const bool hasDepth = desc.m_DepthTarget.IsValid();
        if (desc.m_Name.empty() || (!draw && !external) || (hasColor && hasSwap) ||
            (!hasColor && !hasSwap && !hasDepth) || (hasSwap && hasDepth))
        {
            throw std::invalid_argument("RenderGraph raster pass requires a name, callback, and valid attachments");
        }
        Pass pass{.m_Raster = std::move(desc), .m_Execute = std::move(draw), .m_ExternalExecute = std::move(external)};
        auto& raster = pass.m_Raster;
        pass.m_Uses.reserve(raster.m_ReadTextures.size() + raster.m_ReadBuffers.size() +
            raster.m_TextureUses.size() + raster.m_BufferUses.size() + 2);
        const auto addUse = [&](ResourceUse use) { AddDeclaredUse(pass, use); };
        if (hasColor)
        {
            const auto index = Resolve(raster.m_ColorTarget);
            if (!IsTextureAccess(m_Resources[index].m_TextureDesc.m_Usage, ResourceAccess::RenderTarget))
            {
                throw std::invalid_argument("RenderGraph color target lacks render-target usage");
            }
            addUse({index, ResourceAccess::RenderTarget, raster.m_ColorLoad == AttachmentLoadOp::Load,
                    true, raster.m_ColorStore == AttachmentStoreOp::Discard});
        }
        if (std::ranges::any_of(raster.m_SurfaceTargets, [](auto handle) { return handle.IsValid(); }))
        {
            if (!hasColor || !hasDepth || !raster.m_DepthAttachment.m_bPrepassedDepth ||
                raster.m_DepthLoad != AttachmentLoadOp::Load ||
                m_Resources[Resolve(raster.m_DepthTarget)].m_TextureDesc.m_Format != Format::D32Float)
                throw std::invalid_argument("RenderGraph surface attachments require prepassed D32 depth");
            const auto& primary = m_Resources[Resolve(raster.m_ColorTarget)].m_TextureDesc;
            for (auto handle : raster.m_SurfaceTargets)
            {
                if (!handle.IsValid() || std::ranges::count(raster.m_SurfaceTargets, handle) != 1)
                    throw std::invalid_argument("RenderGraph missing or duplicate surface attachment");
                const auto index = Resolve(handle);
                const auto& texture = m_Resources[index].m_TextureDesc;
                if (primary.m_Format != Format::R16G16B16A16Float ||
                    texture.m_Format != Format::R32G32B32A32Float ||
                    texture.m_Width != primary.m_Width || texture.m_Height != primary.m_Height ||
                    !IsTextureAccess(texture.m_Usage, ResourceAccess::RenderTarget))
                    throw std::invalid_argument("RenderGraph invalid surface attachment");
                addUse({index, ResourceAccess::RenderTarget, false, true, false});
            }
        }
        if (hasSwap)
        {
            addUse({Resolve(raster.m_SwapChainTarget), ResourceAccess::RenderTarget,
                    raster.m_ColorLoad == AttachmentLoadOp::Load, true,
                    raster.m_ColorStore == AttachmentStoreOp::Discard});
        }
        if (hasDepth)
        {
            const auto index = Resolve(raster.m_DepthTarget);
            const TextureDesc& depth = m_Resources[index].m_TextureDesc;
            if (!GetFormatInfo(depth.m_Format).m_bIsDepthStencil ||
                !IsTextureAccess(depth.m_Usage, ResourceAccess::DepthWrite))
            {
                throw std::invalid_argument("RenderGraph depth target requires a depth texture");
            }
            if (hasColor)
            {
                const TextureDesc& color = m_Resources[Resolve(raster.m_ColorTarget)].m_TextureDesc;
                if (depth.m_Width != color.m_Width || depth.m_Height != color.m_Height)
                {
                    throw std::invalid_argument("RenderGraph color and depth extents differ");
                }
            }
            raster.m_DepthAttachment.m_bEnabled = true;
            raster.m_DepthAttachment.m_Format = depth.m_Format;
            addUse({index, ResourceAccess::DepthWrite, raster.m_DepthLoad == AttachmentLoadOp::Load,
                    true, raster.m_DepthStore == AttachmentStoreOp::Discard});
        }
        for (auto handle : raster.m_ReadTextures)
        {
            const auto index = Resolve(handle);
            if (!IsTextureAccess(m_Resources[index].m_TextureDesc.m_Usage, ResourceAccess::ShaderResource))
            {
                throw std::invalid_argument("RenderGraph shader read requires shader-resource usage");
            }
            addUse({index, ResourceAccess::ShaderResource, true, false});
        }
        for (auto handle : raster.m_ReadBuffers)
        {
            const auto index = Resolve(handle);
            const auto access = GetDefaultBufferAccess(m_Resources[index].m_BufferDesc.m_Usage);
            if (access != ResourceAccess::VertexOrIndexBuffer)
            {
                throw std::invalid_argument("RenderGraph raster draw inputs require vertex or index buffers");
            }
            addUse({index, access, true, false});
        }
        AddRangedUses(pass, raster.m_TextureUses, raster.m_BufferUses, true);
        m_Passes.push_back(std::move(pass));
    }

    void RenderGraphBuilder::AddComputePass(RenderGraphComputePassDesc desc, RenderGraphComputeExecute execute)
    {
        RequireMutable();
        if (desc.m_Name.empty() || !execute || (desc.m_WriteBuffers.empty() && desc.m_TextureUses.empty() && desc.m_BufferUses.empty()))
        {
            throw std::invalid_argument("RenderGraph compute pass requires a name, callback, and resource declarations");
        }
        Pass pass{.m_Compute = std::move(desc), .m_ComputeExecute = std::move(execute), .m_Kind = PassKind::Compute};
        pass.m_Uses.reserve(pass.m_Compute.m_WriteBuffers.size() + pass.m_Compute.m_TextureUses.size() +
            pass.m_Compute.m_BufferUses.size());
        for (const auto handle : pass.m_Compute.m_WriteBuffers)
        {
            const auto index = Resolve(handle);
            if (m_Resources[index].m_BufferDesc.m_Usage != BufferUsage::Storage)
            {
                throw std::invalid_argument("RenderGraph compute write requires a storage buffer");
            }
            if (pass.m_DeclaredWrites.insert(index).second)
            {
                AddDeclaredUse(pass, {index, ResourceAccess::UnorderedAccess, false, true});
            }
        }
        AddRangedUses(pass, pass.m_Compute.m_TextureUses, pass.m_Compute.m_BufferUses, false);
        m_Passes.push_back(std::move(pass));
    }

    void RenderGraphBuilder::AddBufferCopyPass(RenderGraphBufferCopyDesc desc)
    {
        RequireMutable();
        const auto source = Resolve(desc.m_Source);
        const auto destination = Resolve(desc.m_Destination);
        if (desc.m_Name.empty() || source == destination || desc.m_SizeInBytes == 0 ||
            !IsRangeValid(desc.m_SourceOffset, desc.m_SizeInBytes, m_Resources[source].m_BufferDesc.m_SizeInBytes) ||
            !IsRangeValid(desc.m_DestinationOffset, desc.m_SizeInBytes, m_Resources[destination].m_BufferDesc.m_SizeInBytes) ||
            !IsBufferAccess(m_Resources[source].m_BufferDesc.m_Usage, ResourceAccess::CopySource) ||
            !IsBufferAccess(m_Resources[destination].m_BufferDesc.m_Usage, ResourceAccess::CopyDest))
        {
            throw std::invalid_argument("RenderGraph buffer copy requires valid distinct buffers and ranges");
        }
        m_Passes.push_back(Pass{
            .m_Copy = std::move(desc),
            .m_Uses = {{source, ResourceAccess::CopySource, true, false, false,
                        desc.m_SourceOffset, desc.m_SourceOffset + desc.m_SizeInBytes},
                       {destination, ResourceAccess::CopyDest, false, true, false,
                        desc.m_DestinationOffset, desc.m_DestinationOffset + desc.m_SizeInBytes}},
            .m_Kind = PassKind::Copy,
        });
    }

    RenderGraphBuilder::Compiled RenderGraphBuilder::Compile() const
    {
        struct Hazard
        {
            std::size_t m_Writer = NoPass;
            std::vector<std::size_t> m_Readers;
            std::vector<std::size_t> m_LeadingReads;
            bool m_bAvailable;
        };

        Compiled result;
        result.m_DependsOn.resize(m_Passes.size());
        result.m_FirstUse.resize(m_Resources.size(), NoPass);
        result.m_LastUse.resize(m_Resources.size(), NoPass);
        struct ResourceHazards
        {
            std::vector<std::uint64_t> m_Boundaries;
            std::vector<Hazard> m_Segments;
        };
        std::vector<ResourceHazards> hazards(m_Resources.size());
        for (const auto& pass : m_Passes)
            for (const auto& use : pass.m_Uses)
            {
                auto& boundaries = hazards[use.m_Resource].m_Boundaries;
                boundaries.push_back(use.m_Begin);
                boundaries.push_back(use.m_End);
            }
        for (std::size_t index = 0; index < m_Resources.size(); ++index)
        {
            auto& [boundaries, segments] = hazards[index];
            if (boundaries.empty()) continue;
            boundaries.push_back(0);
            boundaries.push_back(GetResourceExtent(index));
            std::ranges::sort(boundaries);
            boundaries.erase(std::unique(boundaries.begin(), boundaries.end()), boundaries.end());
            segments.resize(boundaries.size() - 1, Hazard{.m_bAvailable = !m_Resources[index].m_bTransient});
        }
        const auto addDependency = [&](std::size_t pass, std::size_t prerequisite)
        {
            if (prerequisite == NoPass || pass == prerequisite)
            {
                return;
            }
            auto& dependencies = result.m_DependsOn[pass];
            if (std::ranges::find(dependencies, prerequisite) == dependencies.end())
            {
                dependencies.push_back(prerequisite);
            }
        };
        for (std::size_t pass = 0; pass < m_Passes.size(); ++pass)
        {
            for (const auto& use : m_Passes[pass].m_Uses)
            {
                auto& [boundaries, segments] = hazards[use.m_Resource];
                const auto first = static_cast<std::size_t>(std::ranges::lower_bound(boundaries, use.m_Begin) - boundaries.begin());
                for (auto slot = first; boundaries[slot] < use.m_End; ++slot)
                {
                    auto& hazard = segments[slot];
                    addDependency(pass, hazard.m_Writer);
                    if (use.m_bReads && !hazard.m_bAvailable)
                    {
                        if (hazard.m_Writer != NoPass || use.m_bWrites)
                            throw std::logic_error("RenderGraph pass " + m_Passes[pass].GetName() +
                                " read has no stored producer for " + m_Resources[use.m_Resource].m_Name + " range [" +
                                std::to_string(boundaries[slot]) + ", " + std::to_string(boundaries[slot + 1]) + ")");
                        hazard.m_LeadingReads.push_back(pass);
                        continue;
                    }
                    if (!use.m_bWrites)
                    {
                        hazard.m_Readers.push_back(pass);
                        continue;
                    }
                    for (auto reader : hazard.m_Readers)
                        addDependency(pass, reader);
                    hazard.m_Readers.clear();
                    if (!hazard.m_LeadingReads.empty() && use.m_bDiscards)
                        throw std::logic_error("RenderGraph pass " + m_Passes[pass].GetName() + " discards first producer of " +
                            m_Resources[use.m_Resource].m_Name + " range [" + std::to_string(boundaries[slot]) + ", " +
                            std::to_string(boundaries[slot + 1]) + ")");
                    for (auto reader : hazard.m_LeadingReads)
                    {
                        addDependency(reader, pass);
                        hazard.m_Readers.push_back(reader);
                    }
                    hazard.m_LeadingReads.clear();
                    hazard.m_Writer = pass;
                    hazard.m_bAvailable = !use.m_bDiscards;
                }
            }
        }
        for (std::size_t index = 0; index < hazards.size(); ++index)
        {
            const auto& resource = m_Resources[index];
            const auto& [boundaries, segments] = hazards[index];
            for (std::size_t slot = 0; slot < segments.size(); ++slot)
            {
                const auto& segment = segments[slot];
                if (!segment.m_LeadingReads.empty() ||
                    (!segment.m_bAvailable && resource.m_FinalAccess != ResourceAccess::Unknown))
                {
                    const auto consumer = segment.m_LeadingReads.empty() ? std::string("external final access") :
                        m_Passes[segment.m_LeadingReads.front()].GetName();
                    throw std::logic_error("RenderGraph pass " + consumer + " missing producer for " + resource.m_Name +
                        " range [" + std::to_string(boundaries[slot]) + ", " + std::to_string(boundaries[slot + 1]) + ")");
                }
            }
        }
        std::vector<std::vector<std::size_t>> consumers(m_Passes.size());
        std::vector<std::size_t> remaining(m_Passes.size());
        std::vector<std::size_t> ready;
        for (std::size_t pass = 0; pass < m_Passes.size(); ++pass)
        {
            remaining[pass] = result.m_DependsOn[pass].size();
            if (remaining[pass] == 0)
            {
                ready.push_back(pass);
            }
            for (auto dependency : result.m_DependsOn[pass])
            {
                consumers[dependency].push_back(pass);
            }
        }
        // A min heap stabilizes independent passes by declaration order.
        std::ranges::make_heap(ready, std::greater<>{});
        while (!ready.empty())
        {
            std::ranges::pop_heap(ready, std::greater<>{});
            const auto pass = ready.back();
            ready.pop_back();
            for (const auto& use : m_Passes[pass].m_Uses)
            {
                auto& first = result.m_FirstUse[use.m_Resource];
                if (first == NoPass)
                {
                    first = result.m_Order.size();
                }
                result.m_LastUse[use.m_Resource] = result.m_Order.size();
            }
            result.m_Order.push_back(pass);
            for (auto consumer : consumers[pass])
            {
                if (--remaining[consumer] == 0)
                {
                    ready.push_back(consumer);
                    std::ranges::push_heap(ready, std::greater<>{});
                }
            }
        }
        if (result.m_Order.size() != m_Passes.size())
        {
            throw std::logic_error("RenderGraph dependency cycle");
        }
        return result;
    }

    void RenderGraphBuilder::Execute(IRHICommandList& commandList)
    {
        ExecuteInternal(nullptr, commandList);
    }

    void RenderGraphBuilder::Execute(IRHIDevice& device, IRHICommandList& commandList)
    {
        ExecuteInternal(&device, commandList);
    }

    void RenderGraphBuilder::ExecuteInternal(IRHIDevice* device, IRHICommandList& commandList)
    {
        RequireMutable();
        m_Placements.clear();
        auto prepareEvent = Trace("Graph.CompileAndPlace");
        const auto start = std::chrono::steady_clock::now();
        const auto compiled = Compile();
        m_CompileMilliseconds = std::chrono::duration<double, std::milli>(
            std::chrono::steady_clock::now() - start).count();
        for (std::size_t index = 0; index < m_Resources.size(); ++index)
        {
            const auto& resource = m_Resources[index];
            if (resource.m_bTransient && compiled.m_FirstUse[index] != NoPass && device == nullptr)
            {
                throw std::logic_error("RenderGraph transient resources require an RHI device");
            }
            if (resource.m_Resource == nullptr ||
                (compiled.m_FirstUse[index] == NoPass && resource.m_FinalAccess == ResourceAccess::Unknown))
            {
                continue;
            }
            const auto upload = resource.m_Resource->GetUploadDependency();
            if (upload.m_FenceValue != 0 &&
                (upload.m_Queue == nullptr ||
                 (upload.m_Queue->GetCompletedFenceValue() < upload.m_FenceValue &&
                  (resource.m_UploadDependency != upload || !commandList.CanConsumeUpload(upload)))))
            {
                throw std::logic_error("RenderGraph requires an explicit pending upload dependency for " + resource.m_Name);
            }
            const auto current = resource.m_Resource->GetCurrentAccess();
            bool mismatched = resource.m_InitialAccess != ResourceAccess::Unknown &&
                current != ResourceAccess::Unknown && current != resource.m_InitialAccess;
            if (resource.m_Kind == RenderGraphResourceKind::Texture && resource.m_InitialAccess != ResourceAccess::Unknown)
            {
                const auto& texture = static_cast<const IRHITexture&>(*resource.m_Resource);
                for (std::uint32_t mip = 0; mip < resource.m_TextureDesc.m_MipLevels; ++mip)
                    mismatched |= texture.GetMipAccess(mip) != ResourceAccess::Unknown && texture.GetMipAccess(mip) != resource.m_InitialAccess;
            }
            if (mismatched)
            {
                throw std::logic_error("RenderGraph imported initial access does not match " + resource.m_Name);
            }
        }

        auto placed = device && m_TransientPool && m_TransientPool->GetMode() != RenderGraphTransientMode::Committed ?
            AllocatePlacements(*device, commandList, compiled) : std::vector<PlacedResource>{};
        prepareEvent.End();
        // Full-resolution intermediates (opaque snapshot, object motion and
        // film) have disjoint lifetimes. Reuse a compatible native image only
        // after the source pass has ended. Its original pool lease remains
        // InRecording until the command-list submission or abandonment callback.
        // A multi-mip texture can have mixed states, so restrict this shortcut
        // to single-mip render targets, never a placed heap or external resource.
        const bool recycle = m_TransientPool && m_TransientPool->GetMode() == RenderGraphTransientMode::Committed &&
            commandList.SupportsSubmissionFenceNotifications();
        std::vector<IRHITexture*> retired;
        m_bExecuting = true;
        const auto releaseTransient = [this](Resource& resource)
        {
            m_ResourceSlots.erase(resource.m_Resource);
            resource.m_Resource = nullptr;
            resource.m_OwnedTexture.reset();
            resource.m_OwnedBuffer.reset();
        };
        for (auto& resource : m_Resources)
        {
            resource.m_CurrentAccess = resource.m_InitialAccess;
            resource.m_CurrentMipAccess.clear();
        }
        try
        {
            for (std::size_t ordinal = 0; ordinal < compiled.m_Order.size(); ++ordinal)
            {
                const Pass& pass = m_Passes[compiled.m_Order[ordinal]];
                RenderCpuScope record(m_Trace, pass.GetName(), "Record.");
                for (const auto& use : pass.m_Uses)
                {
                    auto& resource = m_Resources[use.m_Resource];
                    if (resource.m_bTransient && resource.m_Resource == nullptr)
                    {
                        const bool texture = resource.m_Kind == RenderGraphResourceKind::Texture;
                        if (!placed.empty() && placed[use.m_Resource].m_Resource)
                        {
                            auto& placement = placed[use.m_Resource];
                            commandList.ActivateTransientResource(*placement.m_Heap,
                                placement.m_AliasBefore ? placed[*placement.m_AliasBefore].m_Resource.get() : nullptr,
                                *placement.m_Resource);
                            m_TransientPool->CountPlacement(placement.m_AliasBefore.has_value());
                            resource.m_Resource = placement.m_Resource.get();
                        }
                        else
                        {
                            if (recycle && texture && !retired.empty())
                                resource.m_Resource = m_TransientPool->ReuseRecordedTexture(retired, resource.m_TextureDesc);
                            if (m_TransientPool && !resource.m_Resource)
                                resource.m_Resource = texture ? m_TransientPool->Acquire(*device, commandList, resource.m_TextureDesc) :
                                    m_TransientPool->Acquire(*device, commandList, resource.m_BufferDesc);
                            if (!resource.m_Resource && texture)
                            {
                                resource.m_OwnedTexture = device->CreateTexture(resource.m_TextureDesc);
                                resource.m_Resource = resource.m_OwnedTexture.Get();
                            }
                            else if (!resource.m_Resource)
                            {
                                resource.m_OwnedBuffer = device->CreateBuffer(resource.m_BufferDesc);
                                resource.m_Resource = resource.m_OwnedBuffer.Get();
                            }
                        }
                        if (resource.m_Resource == nullptr)
                        {
                            throw std::runtime_error("RenderGraph could not allocate " + resource.m_Name);
                        }
                        m_ResourceSlots.emplace(resource.m_Resource, use.m_Resource);
                        resource.m_CurrentAccess = resource.m_Resource->GetCurrentAccess();
                    }
                    const bool textureUse = resource.m_Kind == RenderGraphResourceKind::Texture;
                    const auto firstMip = textureUse ? static_cast<std::uint32_t>(use.m_Begin) : 0;
                    const auto endMip = textureUse ? static_cast<std::uint32_t>(use.m_End) : 0;
                    if (use.m_Access == ResourceAccess::UnorderedAccess)
                    {
                        if (textureUse)
                        {
                            auto& texture = *static_cast<IRHITexture*>(resource.m_Resource);
                            for (auto mip = firstMip; mip < endMip; ++mip)
                            {
                                if (GetTextureMipAccess(resource, mip) != ResourceAccess::UnorderedAccess) continue;
                                commandList.UnorderedAccessBarrier(texture);
                                break;
                            }
                        }
                        else if (resource.m_Resource->GetCurrentAccess() == ResourceAccess::UnorderedAccess)
                            commandList.UnorderedAccessBarrier(*static_cast<IRHIBuffer*>(resource.m_Resource));
                    }
                    TransitionResource(commandList, resource, use.m_Access, {firstMip, endMip - firstMip});
                }
                commandList.BeginDebugLabel(pass.GetName());
                WithRenderPass([&]() { ExecutePass(pass, commandList); },
                               [&]() { commandList.EndDebugLabel(); });
                for (const auto& use : pass.m_Uses)
                {
                    auto& resource = m_Resources[use.m_Resource];
                    if (resource.m_bTransient && resource.m_Resource && compiled.m_LastUse[use.m_Resource] == ordinal)
                    {
                        if (recycle && resource.m_Kind == RenderGraphResourceKind::Texture && !resource.m_OwnedTexture &&
                            resource.m_TextureDesc.m_MipLevels == 1 &&
                            HasTextureUsage(resource.m_TextureDesc.m_Usage, TextureUsage::RenderTarget))
                            retired.push_back(static_cast<IRHITexture*>(resource.m_Resource));
                        releaseTransient(resource);
                    }
                }
            }
            for (auto& resource : m_Resources)
            {
                if (resource.m_FinalAccess != ResourceAccess::Unknown)
                {
                    TransitionResource(commandList, resource, resource.m_FinalAccess);
                }
            }
        }
        catch (...)
        {
            for (auto& resource : m_Resources)
            {
                if (resource.m_bTransient)
                {
                    releaseTransient(resource);
                }
                else if (resource.m_InitialAccess != ResourceAccess::Unknown)
                {
                    try { TransitionResource(commandList, resource, resource.m_InitialAccess); } catch (...) {}
                }
            }
            m_bExecuting = false;
            throw;
        }
        m_bExecuting = false;
        m_bExecuted = true;
    }

    void RenderGraphBuilder::ExecutePass(const Pass& pass, IRHICommandList& commandList) const
    {
        const auto passIndex = static_cast<std::size_t>(&pass - m_Passes.data());
        if (pass.m_Kind == PassKind::Compute)
        {
            RenderGraphComputeEncoder encoder(commandList, *this, passIndex, pass.m_DeclaredWrites);
            pass.m_ComputeExecute(encoder);
            if (encoder.m_Written.size() != pass.m_DeclaredWrites.size())
            {
                throw std::logic_error("RenderGraph compute pass did not write each declared output");
            }
            return;
        }
        if (pass.m_Kind == PassKind::Copy)
        {
            const auto& copy = pass.m_Copy;
            commandList.CopyBuffer(
                *static_cast<IRHIBuffer*>(m_Resources[Resolve(copy.m_Source)].m_Resource), copy.m_SourceOffset,
                *static_cast<IRHIBuffer*>(m_Resources[Resolve(copy.m_Destination)].m_Resource), copy.m_DestinationOffset,
                copy.m_SizeInBytes);
            return;
        }
        const auto& raster = pass.m_Raster;
        const auto execute = [&]()
        {
            const auto attachmentPipeline = raster.m_ColorTarget.IsValid() || raster.m_SwapChainTarget.IsValid()
                ? GraphicsPipeline::Surface : GraphicsPipeline::DepthOnly;
            RenderGraphRasterEncoder encoder(commandList, *this, passIndex, attachmentPipeline);
            if (pass.m_Execute)
            {
                pass.m_Execute(encoder);
            }
            if (pass.m_ExternalExecute)
            {
                pass.m_ExternalExecute(commandList);
            }
        };
        if (raster.m_SwapChainTarget.IsValid())
        {
            auto& swapChain = *m_Resources[Resolve(raster.m_SwapChainTarget)].m_SwapChain;
            commandList.BeginSwapChainRenderPass(swapChain, SwapChainRenderPassDesc{
                .m_ColorClear = raster.m_ColorClear,
                .m_DepthAttachment = raster.m_DepthAttachment,
                .m_Viewport = raster.m_Viewport,
                .m_ColorLoad = raster.m_ColorLoad,
                .m_ColorStore = raster.m_ColorStore,
                .m_bGraphManaged = true,
            });
            WithRenderPass(execute, [&]() { commandList.EndSwapChainRenderPass(swapChain); });
        }
        else
        {
            const auto getTexture = [&](RenderGraphTextureHandle handle)
            {
                return handle.IsValid() ? static_cast<IRHITexture*>(m_Resources[Resolve(handle)].m_Resource) : nullptr;
            };
            commandList.BeginTextureRenderPass(TextureRenderPassDesc{
                .m_ColorTarget = getTexture(raster.m_ColorTarget),
                .m_ColorClear = raster.m_ColorClear,
                .m_DepthAttachment = raster.m_DepthAttachment,
                .m_Viewport = raster.m_Viewport,
                .m_DepthTarget = getTexture(raster.m_DepthTarget),
                .m_ColorLoad = raster.m_ColorLoad,
                .m_ColorStore = raster.m_ColorStore,
                .m_DepthLoad = raster.m_DepthLoad,
                .m_DepthStore = raster.m_DepthStore,
                .m_bGraphManaged = true,
                .m_SurfaceTargets = {getTexture(raster.m_SurfaceTargets[0]), getTexture(raster.m_SurfaceTargets[1]),
                    getTexture(raster.m_SurfaceTargets[2]), getTexture(raster.m_SurfaceTargets[3])},
            });
            WithRenderPass(execute, [&]() { commandList.EndTextureRenderPass(); });
        }
    }

    ResourceAccess RenderGraphBuilder::GetTextureMipAccess(const Resource& resource, std::uint32_t mip) noexcept
    {
        const auto& texture = static_cast<const IRHITexture&>(*resource.m_Resource);
        const auto access = texture.GetMipAccess(mip);
        if (access != ResourceAccess::Unknown) return access;
        return resource.m_CurrentMipAccess.empty() ? resource.m_CurrentAccess : resource.m_CurrentMipAccess[mip];
    }

    void RenderGraphBuilder::TransitionResource(IRHICommandList& commandList, Resource& resource, ResourceAccess after,
        TextureSubresourceRange range)
    {
        if (resource.m_SwapChain != nullptr)
        {
            if (resource.m_CurrentAccess != after)
            {
                commandList.TransitionSwapChain(*resource.m_SwapChain, resource.m_CurrentAccess, after);
                resource.m_CurrentAccess = after;
            }
            return;
        }
        if (resource.m_Resource == nullptr)
        {
            return;
        }
        if (resource.m_Kind == RenderGraphResourceKind::Texture)
        {
            const auto& texture = static_cast<const IRHITexture&>(*resource.m_Resource);
            const auto count = GetMipRangeCount(range, texture.GetDesc().m_MipLevels);
            const auto end = range.m_FirstMip + count;
            if (texture.GetDesc().m_MipLevels > 1 && resource.m_CurrentMipAccess.empty())
                resource.m_CurrentMipAccess.resize(texture.GetDesc().m_MipLevels, resource.m_CurrentAccess);
            auto first = range.m_FirstMip;
            while (first < end)
            {
                const auto before = GetTextureMipAccess(resource, first);
                auto mergedEnd = first + 1;
                while (mergedEnd < end && GetTextureMipAccess(resource, mergedEnd) == before)
                    ++mergedEnd;
                if (before != after)
                    commandList.Transition({resource.m_Resource, before, after, {first, mergedEnd - first}});
                if (resource.m_CurrentMipAccess.empty())
                    resource.m_CurrentAccess = after;
                else
                    std::fill(resource.m_CurrentMipAccess.begin() + first, resource.m_CurrentMipAccess.begin() + mergedEnd, after);
                first = mergedEnd;
            }
            return;
        }
        const auto backendAccess = resource.m_Resource->GetCurrentAccess();
        if (backendAccess != ResourceAccess::Unknown)
        {
            resource.m_CurrentAccess = backendAccess;
        }
        if (resource.m_CurrentAccess != after)
        {
            commandList.Transition(ResourceTransitionDesc{
                .m_Resource = resource.m_Resource,
                .m_Before = resource.m_CurrentAccess,
                .m_After = after,
            });
            resource.m_CurrentAccess = after;
        }
    }

    bool RenderGraphBuilder::IsDeclaredRead(std::size_t pass, std::size_t index) const
    {
        // Use the same ordered range index as FindUse. A partial mip range,
        // disjoint byte slices or a load/store attachment is not a whole read.
        const auto& entry = m_Passes[pass];
        const auto& heads = entry.m_FirstUseByResource;
        const auto start = heads.empty() ? 0u : index < heads.size() ? heads[index] : NoPass;
        for (auto slot = start; slot < entry.m_Uses.size();
             slot = heads.empty() ? slot + 1 : entry.m_Uses[slot].m_NextUse)
        {
            const auto& use = entry.m_Uses[slot];
            if (use.m_Resource == index && use.m_bReads && !use.m_bWrites &&
                use.m_Begin == 0 && use.m_End == GetResourceExtent(index)) return true;
        }
        return false;
    }

    bool RenderGraphBuilder::IsDeclaredRead(std::size_t pass, const IRHIResource& resource) const
    {
        const auto slot = m_ResourceSlots.find(&resource);
        return slot != m_ResourceSlots.end() && IsDeclaredRead(pass, slot->second);
    }

    std::size_t RenderGraphBuilder::FindUse(std::size_t pass, std::size_t resource, ResourceAccess access,
        std::uint64_t begin, std::uint64_t count) const
    {
        const auto& uses = m_Passes[pass].m_Uses;
        const auto& heads = m_Passes[pass].m_FirstUseByResource;
        const auto first = heads.empty() ? 0u : resource < heads.size() ? heads[resource] : NoPass;
        for (std::size_t slot = first; count && slot < uses.size();
             slot = heads.empty() ? slot + 1 : uses[slot].m_NextUse)
        {
            const auto& use = uses[slot];
            if (use.m_Resource == resource && use.m_Access == access && use.m_Begin <= begin && begin < use.m_End && count <= use.m_End - begin)
                return slot;
        }
        throw std::invalid_argument("RenderGraph pass " + m_Passes[pass].GetName() + " has no " + AccessName(access) +
            " declaration for " + m_Resources[resource].m_Name + " range [" + std::to_string(begin) + ", " +
            std::to_string(begin + count) + ")");
    }

    std::size_t RenderGraphBuilder::FindBufferUse(std::size_t pass, RenderGraphBufferHandle handle,
        ResourceAccess access, BufferRange range) const
    {
        const auto resource = Resolve(handle);
        return FindUse(pass, resource, access, range.m_Offset, GetBufferRangeSize(range, GetResourceExtent(resource)));
    }

    std::size_t RenderGraphBuilder::FindTextureUse(std::size_t pass, RenderGraphTextureHandle handle,
        ResourceAccess access, TextureSubresourceRange range) const
    {
        const auto resource = Resolve(handle);
        return FindUse(pass, resource, access, range.m_FirstMip,
            GetMipRangeCount(range, m_Resources[resource].m_TextureDesc.m_MipLevels));
    }

    std::vector<ShaderBinding> RenderGraphBuilder::ResolveBindings(std::size_t pass, const IRHIPipeline& pipeline,
        std::span<const RenderGraphShaderBinding> bindings) const
    {
        std::vector<ShaderBinding> result;
        result.reserve(bindings.size());
        for (const auto& binding : bindings)
        {
            ShaderBinding native{.m_Name = binding.m_Name, .m_Sampler = binding.m_Sampler,
                .m_BufferRange = binding.m_BufferRange, .m_TextureRange = binding.m_TextureRange,
                .m_StructureStride = binding.m_StructureStride, .m_Constants = binding.m_Constants};
            if (binding.m_Buffer.IsValid())
                native.m_Buffer = static_cast<IRHIBuffer*>(m_Resources[Resolve(binding.m_Buffer)].m_Resource);
            if (binding.m_Texture.IsValid())
                native.m_Texture = static_cast<IRHITexture*>(m_Resources[Resolve(binding.m_Texture)].m_Resource);
            const auto shaderBindings = pipeline.GetBindings();
            const auto reflected = std::ranges::find(shaderBindings, binding.m_Name, &ReflectedShaderBinding::m_Name);
            if (reflected == shaderBindings.end())
                throw std::invalid_argument("RenderGraph pass " + m_Passes[pass].GetName() + " uses unreflected binding " + std::string(binding.m_Name));
            for (const auto& candidate : shaderBindings)
            {
                if (candidate.m_Name != binding.m_Name) continue;
                const auto access = GetBindingAccess(candidate.m_Kind);
                if (binding.m_Buffer.IsValid())
                    static_cast<void>(FindBufferUse(pass, binding.m_Buffer, access, binding.m_BufferRange));
                if (binding.m_Texture.IsValid())
                    static_cast<void>(FindTextureUse(pass, binding.m_Texture, access, binding.m_TextureRange));
            }
            result.push_back(native);
        }
        return result;
    }

    void RenderGraphComputeEncoder::DispatchProgrammable(const IRHIPipeline& pipeline,
        std::span<const RenderGraphShaderBinding> bindings, std::uint32_t x, std::uint32_t y, std::uint32_t z)
    {
        const auto resolved = m_Graph.ResolveBindings(m_PassIndex, pipeline, bindings);
        m_Commands.Dispatch({&pipeline, resolved, x, y, z});
    }

    void RenderGraphRasterEncoder::DrawProgrammable(const RenderGraphProgrammableDraw& desc)
    {
        if (!desc.m_Pipeline)
            throw std::invalid_argument("RenderGraph programmable raster requires a pipeline");
        const auto getBuffer = [&](RenderGraphBufferHandle handle, ResourceAccess access, BufferRange range) -> IRHIBuffer*
        {
            if (!handle.IsValid()) return nullptr;
            static_cast<void>(m_Graph.FindBufferUse(m_PassIndex, handle, access, range));
            return static_cast<IRHIBuffer*>(m_Graph.m_Resources[m_Graph.Resolve(handle)].m_Resource);
        };
        const auto bindings = m_Graph.ResolveBindings(m_PassIndex, *desc.m_Pipeline, desc.m_Bindings);
        const auto indexRange = desc.m_IndirectArguments.IsValid() ? BufferRange{} :
            BufferRange{static_cast<std::uint64_t>(desc.m_StartIndex) * 4u, static_cast<std::uint64_t>(desc.m_IndexCount) * 4u};
        const auto indirectStride = desc.m_IndexBuffer.IsValid() ? 20u : 16u;
        m_Commands.DrawProgrammable({
            .m_Pipeline = desc.m_Pipeline,
            .m_Bindings = bindings,
            .m_VertexBuffer = getBuffer(desc.m_VertexBuffer, ResourceAccess::VertexOrIndexBuffer, {}),
            .m_IndexBuffer = getBuffer(desc.m_IndexBuffer, ResourceAccess::VertexOrIndexBuffer, indexRange),
            .m_VertexStrideInBytes = desc.m_VertexStrideInBytes,
            .m_VertexCount = desc.m_VertexCount,
            .m_IndexCount = desc.m_IndexCount,
            .m_StartIndex = desc.m_StartIndex,
            .m_BaseVertex = desc.m_BaseVertex,
            .m_IndirectArguments = getBuffer(desc.m_IndirectArguments, ResourceAccess::IndirectArgument,
                {desc.m_IndirectOffset, static_cast<std::uint64_t>(desc.m_MaxIndirectCount) * indirectStride}),
            .m_IndirectOffset = desc.m_IndirectOffset,
            .m_MaxIndirectCount = desc.m_MaxIndirectCount,
            .m_IndirectCountBuffer = getBuffer(desc.m_IndirectCountBuffer, ResourceAccess::IndirectArgument,
                {desc.m_IndirectCountOffset, 4}),
            .m_IndirectCountOffset = desc.m_IndirectCountOffset,
        });
    }

    std::string RenderGraphBuilder::Dump() const
    {
        const auto compiled = Compile();
        std::ostringstream out;
        out << "RenderGraph " << m_Name << " epoch=" << m_Epoch << '\n';
        for (std::size_t index = 0; index < m_Resources.size(); ++index)
        {
            const auto& resource = m_Resources[index];
            out << "resource " << resource.m_Name << (resource.m_bTransient ? " transient" : " imported")
                << " initial=" << AccessName(resource.m_InitialAccess)
                << " final=" << AccessName(resource.m_FinalAccess);
            if (compiled.m_FirstUse[index] != NoPass)
            {
                out << " lifetime=" << compiled.m_FirstUse[index] << ".." << compiled.m_LastUse[index];
            }
            out << '\n';
        }
        for (const auto& placement : m_Placements)
        {
            out << "placement " << m_Resources[placement.m_Resource].m_Name << " offset=" << placement.m_Offset
                << " bytes=" << placement.m_Bytes << " alignment=" << placement.m_Alignment;
            if (placement.m_AliasBefore)
                out << " aliases=" << m_Resources[*placement.m_AliasBefore].m_Name;
            out << '\n';
        }
        for (auto pass : compiled.m_Order)
        {
            const auto& entry = m_Passes[pass];
            out << "pass " << entry.GetName() << ' ' << entry.GetKindName();
            if (entry.m_ExternalExecute)
            {
                out << " external";
            }
            for (auto prerequisite : compiled.m_DependsOn[pass])
            {
                out << " after=" << m_Passes[prerequisite].GetName();
            }
            out << '\n';
            for (const auto& use : entry.m_Uses)
            {
                out << "  " << m_Resources[use.m_Resource].m_Name << ' ' << AccessName(use.m_Access)
                    << (use.m_bReads ? " read" : "") << (use.m_bWrites ? " write" : "")
                    << (use.m_bDiscards ? " discard" : "") << " range=[" << use.m_Begin << ',' << use.m_End << ")\n";
            }
        }
        return out.str();
    }

    std::string RenderGraphBuilder::DumpJson() const
    {
        using Ant::Json::Value;
        const auto compiled = Compile();
        const auto ordinal = [](std::size_t index)
        {
            return index == NoPass ? Value::Null() : Value::FromUInt64(index);
        };
        Value::Array resources;
        resources.reserve(m_Resources.size());
        for (std::size_t index = 0; index < m_Resources.size(); ++index)
        {
            const auto& resource = m_Resources[index];
            const char* kind = "texture";
            if (resource.m_Kind == RenderGraphResourceKind::Buffer)
            {
                kind = "buffer";
            }
            else if (resource.m_Kind == RenderGraphResourceKind::SwapChain)
            {
                kind = "swapchain";
            }
            resources.push_back(Value::FromObject({
                {"id", Value::FromUInt64(index)},
                {"name", Value::FromString(resource.m_Name)},
                {"kind", Value::FromString(kind)},
                {"transient", Value::FromBool(resource.m_bTransient)},
                {"initialAccess", Value::FromString(AccessName(resource.m_InitialAccess))},
                {"finalAccess", Value::FromString(AccessName(resource.m_FinalAccess))},
                {"firstUse", ordinal(compiled.m_FirstUse[index])},
                {"lastUse", ordinal(compiled.m_LastUse[index])},
                {"uploadFence", Value::FromUInt64(resource.m_UploadDependency.m_FenceValue)},
            }));
        }
        Value::Array placementDiagnostics;
        for (const auto& placement : m_Placements)
        {
            placementDiagnostics.push_back(Value::FromObject({
                {"resource", Value::FromUInt64(placement.m_Resource)},
                {"heapClass", Value::FromUInt64(static_cast<std::uint32_t>(placement.m_HeapClass))},
                {"offset", Value::FromUInt64(placement.m_Offset)}, {"bytes", Value::FromUInt64(placement.m_Bytes)},
                {"alignment", Value::FromUInt64(placement.m_Alignment)},
                {"firstUse", Value::FromUInt64(placement.m_FirstUse)}, {"lastUse", Value::FromUInt64(placement.m_LastUse)},
                {"aliasBefore", placement.m_AliasBefore ? Value::FromUInt64(*placement.m_AliasBefore) : Value::Null()},
            }));
        }
        Value::Array passes;
        passes.reserve(compiled.m_Order.size());
        for (const auto id : compiled.m_Order)
        {
            const auto& pass = m_Passes[id];
            Value::Array dependencies;
            for (const auto dependency : compiled.m_DependsOn[id])
            {
                dependencies.push_back(Value::FromUInt64(dependency));
            }
            Value::Array uses;
            for (const auto& use : pass.m_Uses)
            {
                uses.push_back(Value::FromObject({
                    {"resource", Value::FromUInt64(use.m_Resource)},
                    {"access", Value::FromString(AccessName(use.m_Access))},
                    {"read", Value::FromBool(use.m_bReads)},
                    {"write", Value::FromBool(use.m_bWrites)},
                    {"discard", Value::FromBool(use.m_bDiscards)},
                    {"rangeBegin", Value::FromUInt64(use.m_Begin)},
                    {"rangeEnd", Value::FromUInt64(use.m_End)},
                }));
            }
            passes.push_back(Value::FromObject({
                {"id", Value::FromUInt64(id)},
                {"name", Value::FromString(pass.GetName())},
                {"kind", Value::FromString(pass.GetKindName())},
                {"external", Value::FromBool(static_cast<bool>(pass.m_ExternalExecute))},
                {"dependsOn", Value::FromArray(std::move(dependencies))},
                {"uses", Value::FromArray(std::move(uses))},
            }));
        }
        return Ant::Json::Write(Value::FromObject({
            {"version", Value::FromUInt64(1)},
            {"name", Value::FromString(m_Name)},
            {"epoch", Value::FromUInt64(m_Epoch)},
            {"resources", Value::FromArray(std::move(resources))},
            {"transientPlacements", Value::FromArray(std::move(placementDiagnostics))},
            {"passes", Value::FromArray(std::move(passes))},
        }));
    }

    const std::string& RenderGraphBuilder::Pass::GetName() const noexcept
    {
        switch (m_Kind)
        {
        case PassKind::Copy: return m_Copy.m_Name;
        case PassKind::Compute: return m_Compute.m_Name;
        default: return m_Raster.m_Name;
        }
    }

    const char* RenderGraphBuilder::Pass::GetKindName() const noexcept
    {
        switch (m_Kind)
        {
        case PassKind::Copy: return "copy";
        case PassKind::Compute: return "compute";
        default: return "raster";
        }
    }

    void RenderGraphComputeEncoder::SetComputePipeline(ComputePipeline pipeline)
    {
        if (pipeline != ComputePipeline::FillUint32)
        {
            throw std::invalid_argument("RenderGraph compute encoder received an unsupported pipeline");
        }
        m_Dispatch = ComputeDispatchDesc{.m_Pipeline = pipeline};
        m_bHasComputePipeline = true;
        m_bHasConstants = false;
    }

    void RenderGraphComputeEncoder::BindStorageBuffer(std::uint32_t slot, RenderGraphBufferHandle handle)
    {
        if (!m_bHasComputePipeline)
        {
            throw std::logic_error("RenderGraph storage binding requires a compute pipeline");
        }
        const auto index = m_Graph.Resolve(handle);
        if (slot != 0 || !m_DeclaredWrites.contains(index))
        {
            throw std::invalid_argument("RenderGraph storage binding requires a declared write buffer at u0");
        }
        m_Dispatch.m_StorageBuffer = static_cast<IRHIBuffer*>(m_Graph.m_Resources[index].m_Resource);
    }

    void RenderGraphComputeEncoder::SetConstants(std::span<const std::uint32_t> constants)
    {
        if (!m_bHasComputePipeline)
        {
            throw std::logic_error("RenderGraph constant binding requires a compute pipeline");
        }
        if (constants.size() != m_Dispatch.m_Constants.size() || constants[3] != 0)
        {
            throw std::invalid_argument("RenderGraph compute constants do not match the FillUint32 layout");
        }
        std::ranges::copy(constants, m_Dispatch.m_Constants.begin());
        m_bHasConstants = true;
    }

    void RenderGraphComputeEncoder::Dispatch(
        std::uint32_t groupCountX, std::uint32_t groupCountY, std::uint32_t groupCountZ)
    {
        if (!m_bHasComputePipeline || !m_bHasConstants || m_Dispatch.m_StorageBuffer == nullptr)
        {
            throw std::logic_error("RenderGraph Dispatch requires a pipeline, storage buffer, and constants");
        }
        m_Dispatch.m_GroupCountX = groupCountX;
        m_Dispatch.m_GroupCountY = groupCountY;
        m_Dispatch.m_GroupCountZ = groupCountZ;
        if (!IsComputeDispatchValid(m_Dispatch))
        {
            throw std::invalid_argument("RenderGraph compute dispatch is outside the storage range or dispatch limit");
        }

        const auto index = m_Graph.m_ResourceSlots.at(m_Dispatch.m_StorageBuffer);
        const auto [written, inserted] = m_Written.insert(index);
        try
        {
            if (!inserted)
            {
                m_Commands.UnorderedAccessBarrier(*m_Dispatch.m_StorageBuffer);
            }
            m_Commands.DispatchCompute(m_Dispatch);
        }
        catch (...)
        {
            if (inserted)
            {
                m_Written.erase(written);
            }
            throw;
        }
    }

    void RenderGraphComputeEncoder::DispatchFillUint32(
        RenderGraphBufferHandle handle, std::uint32_t value, std::uint32_t elementCount, std::uint32_t elementOffset)
    {
        SetComputePipeline(ComputePipeline::FillUint32);
        BindStorageBuffer(0, handle);
        SetConstants(FillUint32Constants{value, elementOffset, elementCount, 0});
        Dispatch(GetFillUint32GroupCount(elementCount));
    }

    const std::string& RenderGraphBuilder::GetName() const noexcept { return m_Name; }
    std::size_t RenderGraphBuilder::GetPassCount() const noexcept { return m_Passes.size(); }

    void RenderGraphRasterEncoder::SetMeshTransformConstants(const MeshTransformConstants& constants)
    {
        m_Commands.SetMeshTransformConstants(constants);
    }

    void RenderGraphRasterEncoder::SetMeshUniformData(const MeshUniformData& uniformData)
    {
        m_Commands.SetMeshUniformData(uniformData);
    }

    void RenderGraphRasterEncoder::SetMaterialBinding(const MaterialBinding& binding)
    {
        for (const auto slot : {binding.m_BaseColor, binding.m_Normal, binding.m_Orm})
        {
            if (slot.m_View != nullptr && !m_Graph.IsDeclaredRead(m_PassIndex, slot.m_View->GetTexture()))
            {
                throw std::invalid_argument("RenderGraph raster encoder received an undeclared sampled texture");
            }
        }
        for (const auto& slot : binding.m_VirtualTextures)
        {
            if (!slot.m_Atlas && !slot.m_PageTable && !slot.m_Feedback)
                continue;
            const auto require = [&](const IRHIResource* resource, ResourceAccess access) {
                const auto item = m_Graph.m_ResourceSlots.find(resource);
                if (item == m_Graph.m_ResourceSlots.end())
                    throw std::invalid_argument("RenderGraph raster encoder received undeclared virtual texture resources");
                static_cast<void>(m_Graph.FindUse(m_PassIndex, item->second, access, 0,
                    m_Graph.GetResourceExtent(item->second)));
            };
            require(slot.m_Atlas ? &slot.m_Atlas->GetTexture() : nullptr, ResourceAccess::ShaderResource);
            require(slot.m_PageTable, ResourceAccess::ShaderResource);
            if (slot.m_Feedback)
                require(slot.m_Feedback, ResourceAccess::UnorderedAccess);
        }
        m_Commands.SetMaterialBinding(binding);
    }

    void RenderGraphRasterEncoder::SetShadowMap(const IRHIShaderResourceView* view)
    {
        if (view != nullptr && !m_Graph.IsDeclaredRead(m_PassIndex, view->GetTexture()))
        {
            throw std::invalid_argument("RenderGraph raster encoder received an undeclared shadow map");
        }
        m_Commands.SetShadowMap(view);
    }

    void RenderGraphRasterEncoder::SetShadowMap(RenderGraphTextureHandle handle)
    {
        const auto index = m_Graph.Resolve(handle);
        if (!m_Graph.IsDeclaredRead(m_PassIndex, index))
        {
            throw std::invalid_argument("RenderGraph raster encoder received an undeclared shadow map");
        }
        const auto& texture = *static_cast<IRHITexture*>(m_Graph.m_Resources[index].m_Resource);
        const auto* view = texture.GetDefaultShaderResourceView();
        if (view == nullptr)
        {
            throw std::logic_error("RenderGraph shadow texture has no shader resource view");
        }
        SetShadowMap(view);
    }

    void RenderGraphRasterEncoder::SetEnvironmentMap(const IRHIShaderResourceView* view)
    {
        if (view != nullptr && !m_Graph.IsDeclaredRead(m_PassIndex, view->GetTexture()))
            throw std::invalid_argument("RenderGraph raster encoder received an undeclared environment map");
        m_Commands.SetEnvironmentMap(view);
    }

    void RenderGraphRasterEncoder::SetSceneLightingBinding(const SceneLightingBinding& binding)
    {
        for (auto* buffer : {binding.m_DiffuseProbes, binding.m_VirtualShadowPages, binding.m_LocalLights, binding.m_ScreenOcclusion})
        {
            if (!buffer)
                continue;
            const auto resource = m_Graph.m_ResourceSlots.find(buffer);
            if (resource == m_Graph.m_ResourceSlots.end())
                throw std::invalid_argument("RenderGraph scene lighting read an undeclared buffer");
            (void)m_Graph.FindUse(m_PassIndex, resource->second, ResourceAccess::ShaderResource,
                0, buffer->GetDesc().m_SizeInBytes);
        }
        for (const auto* image : {binding.m_VirtualShadowAtlas, binding.m_LocalShadowAtlas, binding.m_RadianceHistory})
            if (image && !m_Graph.IsDeclaredRead(m_PassIndex, image->GetTexture()))
                throw std::invalid_argument("RenderGraph scene lighting read an undeclared atlas or history");
        m_Commands.SetSceneLightingBinding(binding);
    }

    void RenderGraphRasterEncoder::SetSceneLightingBinding(SceneLightingBinding binding, RenderGraphBufferHandle occlusion,
        RenderGraphTextureHandle opaqueRadiance)
    {
        if (opaqueRadiance.IsValid())
        {
            const auto index = m_Graph.Resolve(opaqueRadiance);
            if (!m_Graph.IsDeclaredRead(m_PassIndex, index))
                throw std::invalid_argument("RenderGraph refraction requires a declared opaque texture read");
            const auto& texture = *static_cast<IRHITexture*>(m_Graph.m_Resources[index].m_Resource);
            binding.m_RadianceHistory = texture.GetDefaultShaderResourceView();
            if (!binding.m_RadianceHistory)
                throw std::logic_error("Opaque radiance texture requires a shader resource view");
        }
        if (occlusion.IsValid())
            binding.m_ScreenOcclusion = static_cast<IRHIBuffer*>(m_Graph.m_Resources[m_Graph.Resolve(occlusion)].m_Resource);
        SetSceneLightingBinding(binding);
    }

    void RenderGraphRasterEncoder::BeginDepthTile(const ViewportDesc& viewport)
    {
        ValidateGraphicsPipeline(GraphicsPipeline::DepthOnly);
        m_Commands.BeginDepthTile(viewport);
    }

    void RenderGraphRasterEncoder::OnSuccessfulSubmit(std::function<void()> callback)
    {
        m_Commands.OnSuccessfulSubmit(std::move(callback));
    }

    void RenderGraphRasterEncoder::DrawSurfaceLighting(RenderGraphTextureHandle header,
        const std::array<RenderGraphTextureHandle, 4>& surfaces, std::span<const SurfaceMaterial> materials,
        const MeshUniformData& uniforms)
    {
        ValidateGraphicsPipeline(GraphicsPipeline::Surface);
        std::array<const IRHIShaderResourceView*, 5> views{};
        for (std::size_t i = 0; i < views.size(); ++i)
        {
            const auto index = m_Graph.Resolve(i == 0 ? header : surfaces[i-1]);
            if (!m_Graph.IsDeclaredRead(m_PassIndex, index))
                throw std::invalid_argument("RenderGraph undeclared surface input");
            views[i] = static_cast<IRHITexture*>(m_Graph.m_Resources[index].m_Resource)->GetDefaultShaderResourceView();
            if (!views[i]) throw std::invalid_argument("RenderGraph surface requires an SRV");
        }
        m_Commands.DrawSurfaceLighting(views, materials, uniforms);
    }

    void RenderGraphRasterEncoder::DrawTonemap(
        RenderGraphTextureHandle color, const std::array<float, 4>& constants)
    {
        ValidateGraphicsPipeline(GraphicsPipeline::Surface);
        const auto index = m_Graph.Resolve(color);
        if (!m_Graph.IsDeclaredRead(m_PassIndex, index))
            throw std::invalid_argument("RenderGraph tonemap received undeclared scene color");
        const auto& texture = *static_cast<IRHITexture*>(m_Graph.m_Resources[index].m_Resource);
        const auto* view = texture.GetDefaultShaderResourceView();
        if (view == nullptr)
            throw std::logic_error("RenderGraph scene color has no shader resource view");
        m_Commands.DrawTonemap(*view, constants);
    }

    void RenderGraphRasterEncoder::ValidateGraphicsPipeline(GraphicsPipeline pipeline) const
    {
        if (pipeline != m_AttachmentPipeline)
        {
            throw std::invalid_argument("RenderGraph graphics pipeline does not match the raster attachments");
        }
    }

    void RenderGraphRasterEncoder::ValidateGraphicsInput(const IRHIBuffer& buffer) const
    {
        if (!m_Graph.IsDeclaredRead(m_PassIndex, buffer))
        {
            throw std::invalid_argument("RenderGraph raster encoder received an undeclared draw buffer");
        }
    }

    void RenderGraphRasterEncoder::DrawMesh(const DrawMeshDesc& desc)
    {
        for (const auto* buffer : {desc.m_VertexBuffer, desc.m_IndexBuffer})
        {
            if (buffer == nullptr)
            {
                throw std::invalid_argument("RenderGraph raster encoder received a null draw buffer");
            }
            ValidateGraphicsInput(*buffer);
        }
        m_Commands.DrawMesh(desc);
    }

    void RenderGraphRasterEncoder::DrawMeshIndexedIndirect(
        const DrawMeshDesc& desc, IRHIBuffer& arguments, std::uint64_t offset, std::uint32_t count)
    {
        ValidateGraphicsPipeline(m_AttachmentPipeline);
        if (!desc.m_VertexBuffer || !desc.m_IndexBuffer || count == 0)
            throw std::invalid_argument("RenderGraph indirect draw requires geometry and at least one argument");
        ValidateGraphicsInput(*desc.m_VertexBuffer);
        ValidateGraphicsInput(*desc.m_IndexBuffer);
        const auto item = m_Graph.m_ResourceSlots.find(&arguments);
        if (item == m_Graph.m_ResourceSlots.end())
            throw std::invalid_argument("RenderGraph indirect draw requires declared arguments");
        static_cast<void>(m_Graph.FindUse(m_PassIndex, item->second, ResourceAccess::IndirectArgument,
            offset, static_cast<std::uint64_t>(count) * 20));
        m_Commands.DrawMeshIndexedIndirect(desc, arguments, offset, count);
    }

    void RenderGraphComputeEncoder::UploadBufferRange(
        RenderGraphBufferHandle handle, std::uint64_t offset, std::span<const std::byte> bytes)
    {
        if (bytes.empty())
            throw std::invalid_argument("RenderGraph buffer upload requires bytes");
        static_cast<void>(m_Graph.FindBufferUse(m_PassIndex, handle, ResourceAccess::CopyDest, {offset, bytes.size()}));
        auto& target = *static_cast<IRHIBuffer*>(m_Graph.m_Resources[m_Graph.Resolve(handle)].m_Resource);
        m_Commands.UploadBufferRange(target, offset, bytes);
    }

    void RenderGraphComputeEncoder::UploadTextureRegion(RenderGraphTextureHandle handle,
        std::uint32_t x, std::uint32_t y, std::uint32_t width, std::uint32_t height,
        std::uint32_t pitch, std::span<const std::byte> bytes)
    {
        static_cast<void>(m_Graph.FindTextureUse(m_PassIndex, handle, ResourceAccess::CopyDest, {0, 1}));
        auto& target = *static_cast<IRHITexture*>(m_Graph.m_Resources[m_Graph.Resolve(handle)].m_Resource);
        m_Commands.UploadTextureRegion(target, x, y, width, height, pitch, bytes);
    }

    void RenderGraphComputeEncoder::CopyHostBuffer(RenderGraphBufferHandle source,
        RenderGraphBufferHandle destination, std::uint64_t size, std::uint64_t destinationOffset)
    {
        static_cast<void>(m_Graph.FindBufferUse(m_PassIndex, source, ResourceAccess::CopySource, {0, size}));
        static_cast<void>(m_Graph.FindBufferUse(m_PassIndex, destination, ResourceAccess::CopyDest, {destinationOffset, size}));
        auto& src = *static_cast<IRHIBuffer*>(m_Graph.m_Resources[m_Graph.Resolve(source)].m_Resource);
        auto& dst = *static_cast<IRHIBuffer*>(m_Graph.m_Resources[m_Graph.Resolve(destination)].m_Resource);
        m_Commands.CopyBuffer(src, 0, dst, destinationOffset, size);
    }

    void RenderGraphComputeEncoder::OnSubmitFence(std::function<void(std::uint64_t)> callback)
    {
        m_Commands.OnSubmitFence(std::move(callback));
    }
}
