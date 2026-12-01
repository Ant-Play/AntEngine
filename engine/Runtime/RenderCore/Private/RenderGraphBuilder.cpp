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
            default: return "Unknown";
            }
        }

        bool IsTextureAccess(TextureUsage usage, ResourceAccess access)
        {
            switch (access)
            {
            case ResourceAccess::RenderTarget: return HasTextureUsage(usage, TextureUsage::RenderTarget);
            case ResourceAccess::ShaderResource: return HasTextureUsage(usage, TextureUsage::ShaderResource);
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
            case ResourceAccess::ShaderResource: return usage == BufferUsage::Uniform;
            case ResourceAccess::CopySource: return true;
            case ResourceAccess::CopyDest: return usage != BufferUsage::Uniform;
            case ResourceAccess::UnorderedAccess: return usage == BufferUsage::Storage;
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

    RenderGraphBuilder::RenderGraphBuilder(std::string name)
        : m_Name(std::move(name)), m_Owner(AllocateGraphOwner())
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
        m_Resources.clear();
        m_Passes.clear();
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
        if (imported.m_Name.empty())
            imported.m_Name = textureDesc.m_DebugName;
        imported.m_Resource = desc.m_Texture;
        imported.m_TextureDesc = textureDesc;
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
        if (imported.m_Name.empty())
            imported.m_Name = bufferDesc.m_DebugName;
        imported.m_Resource = desc.m_Buffer;
        imported.m_BufferDesc = bufferDesc;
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
        std::vector<ResourceUse> uses;
        std::unordered_map<std::size_t, bool> declaredWrites;
        std::unordered_set<std::size_t> declaredReads;
        const auto addUse = [&](ResourceUse use)
        {
            const auto [entry, inserted] = declaredWrites.emplace(use.m_Resource, use.m_bWrites);
            if (!inserted)
            {
                if (entry->second || use.m_bWrites)
                {
                    throw std::invalid_argument("RenderGraph raster pass reads and writes the same resource");
                }
                return;
            }
            uses.push_back(use);
            if (use.m_bReads && !use.m_bWrites)
            {
                declaredReads.insert(use.m_Resource);
            }
        };
        if (hasColor)
        {
            const auto index = Resolve(desc.m_ColorTarget);
            if (!IsTextureAccess(m_Resources[index].m_TextureDesc.m_Usage, ResourceAccess::RenderTarget))
            {
                throw std::invalid_argument("RenderGraph color target lacks render-target usage");
            }
            addUse({index, ResourceAccess::RenderTarget, desc.m_ColorLoad == AttachmentLoadOp::Load,
                    true, desc.m_ColorStore == AttachmentStoreOp::Discard});
        }
        if (hasSwap)
        {
            addUse({Resolve(desc.m_SwapChainTarget), ResourceAccess::RenderTarget,
                    desc.m_ColorLoad == AttachmentLoadOp::Load, true,
                    desc.m_ColorStore == AttachmentStoreOp::Discard});
        }
        if (hasDepth)
        {
            const auto index = Resolve(desc.m_DepthTarget);
            const TextureDesc& depth = m_Resources[index].m_TextureDesc;
            if (!GetFormatInfo(depth.m_Format).m_bIsDepthStencil ||
                !IsTextureAccess(depth.m_Usage, ResourceAccess::DepthWrite))
            {
                throw std::invalid_argument("RenderGraph depth target requires a depth texture");
            }
            if (hasColor)
            {
                const TextureDesc& color = m_Resources[Resolve(desc.m_ColorTarget)].m_TextureDesc;
                if (depth.m_Width != color.m_Width || depth.m_Height != color.m_Height)
                {
                    throw std::invalid_argument("RenderGraph color and depth extents differ");
                }
            }
            desc.m_DepthAttachment.m_bEnabled = true;
            desc.m_DepthAttachment.m_Format = depth.m_Format;
            addUse({index, ResourceAccess::DepthWrite, desc.m_DepthLoad == AttachmentLoadOp::Load,
                    true, desc.m_DepthStore == AttachmentStoreOp::Discard});
        }
        for (auto handle : desc.m_ReadTextures)
        {
            const auto index = Resolve(handle);
            if (!IsTextureAccess(m_Resources[index].m_TextureDesc.m_Usage, ResourceAccess::ShaderResource))
            {
                throw std::invalid_argument("RenderGraph shader read requires shader-resource usage");
            }
            addUse({index, ResourceAccess::ShaderResource, true, false});
        }
        for (auto handle : desc.m_ReadBuffers)
        {
            const auto index = Resolve(handle);
            const auto access = GetDefaultBufferAccess(m_Resources[index].m_BufferDesc.m_Usage);
            if (access != ResourceAccess::VertexOrIndexBuffer)
            {
                throw std::invalid_argument("RenderGraph raster draw inputs require vertex or index buffers");
            }
            addUse({index, access, true, false});
        }
        m_Passes.push_back(Pass{
            .m_Raster = std::move(desc),
            .m_Execute = std::move(draw),
            .m_ExternalExecute = std::move(external),
            .m_Uses = std::move(uses),
            .m_DeclaredReads = std::move(declaredReads),
        });
    }

    void RenderGraphBuilder::AddComputePass(RenderGraphComputePassDesc desc, RenderGraphComputeExecute execute)
    {
        RequireMutable();
        if (desc.m_Name.empty() || !execute || desc.m_WriteBuffers.empty())
        {
            throw std::invalid_argument("RenderGraph compute pass requires a name, callback, and write buffers");
        }
        std::vector<ResourceUse> uses;
        std::unordered_set<std::size_t> declaredWrites;
        for (const auto handle : desc.m_WriteBuffers)
        {
            const auto index = Resolve(handle);
            if (m_Resources[index].m_BufferDesc.m_Usage != BufferUsage::Storage)
            {
                throw std::invalid_argument("RenderGraph compute write requires a storage buffer");
            }
            if (declaredWrites.insert(index).second)
            {
                uses.push_back({index, ResourceAccess::UnorderedAccess, false, true});
            }
        }
        m_Passes.push_back(Pass{
            .m_Uses = std::move(uses),
            .m_Compute = std::move(desc),
            .m_ComputeExecute = std::move(execute),
            .m_DeclaredWrites = std::move(declaredWrites),
            .m_Kind = PassKind::Compute,
        });
    }

    void RenderGraphBuilder::AddBufferCopyPass(RenderGraphBufferCopyDesc desc)
    {
        RequireMutable();
        const auto source = Resolve(desc.m_Source);
        const auto destination = Resolve(desc.m_Destination);
        if (desc.m_Name.empty() || source == destination || desc.m_SizeInBytes == 0 ||
            !IsRangeValid(desc.m_SourceOffset, desc.m_SizeInBytes, m_Resources[source].m_BufferDesc.m_SizeInBytes) ||
            !IsRangeValid(desc.m_DestinationOffset, desc.m_SizeInBytes, m_Resources[destination].m_BufferDesc.m_SizeInBytes) ||
            !IsBufferAccess(m_Resources[destination].m_BufferDesc.m_Usage, ResourceAccess::CopyDest))
        {
            throw std::invalid_argument("RenderGraph buffer copy requires valid distinct buffers and ranges");
        }
        m_Passes.push_back(Pass{
            .m_Copy = std::move(desc),
            .m_Uses = {{source, ResourceAccess::CopySource, true, false},
                       {destination, ResourceAccess::CopyDest, false, true}},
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
        std::vector<Hazard> hazards;
        hazards.reserve(m_Resources.size());
        for (const auto& resource : m_Resources)
        {
            hazards.push_back(Hazard{.m_bAvailable = !resource.m_bTransient});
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
                auto& hazard = hazards[use.m_Resource];
                addDependency(pass, hazard.m_Writer);
                if (use.m_bReads && !hazard.m_bAvailable)
                {
                    if (hazard.m_Writer != NoPass || use.m_bWrites)
                    {
                        throw std::logic_error("RenderGraph read has no stored producer for " + m_Resources[use.m_Resource].m_Name);
                    }
                    hazard.m_LeadingReads.push_back(pass);
                    continue;
                }
                if (!use.m_bWrites)
                {
                    hazard.m_Readers.push_back(pass);
                    continue;
                }
                for (auto reader : hazard.m_Readers)
                {
                    addDependency(pass, reader);
                }
                hazard.m_Readers.clear();
                if (!hazard.m_LeadingReads.empty() && use.m_bDiscards)
                {
                    throw std::logic_error("RenderGraph first producer discards " + m_Resources[use.m_Resource].m_Name);
                }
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
        for (std::size_t index = 0; index < hazards.size(); ++index)
        {
            const auto& resource = m_Resources[index];
            if (!hazards[index].m_LeadingReads.empty() ||
                (!hazards[index].m_bAvailable && resource.m_FinalAccess != ResourceAccess::Unknown))
            {
                throw std::logic_error("RenderGraph missing producer for " + resource.m_Name);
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
            if (current != ResourceAccess::Unknown && current != resource.m_InitialAccess)
            {
                throw std::logic_error("RenderGraph imported initial access does not match " + resource.m_Name);
            }
        }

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
        }
        try
        {
            for (std::size_t ordinal = 0; ordinal < compiled.m_Order.size(); ++ordinal)
            {
                const Pass& pass = m_Passes[compiled.m_Order[ordinal]];
                for (const auto& use : pass.m_Uses)
                {
                    auto& resource = m_Resources[use.m_Resource];
                    if (resource.m_bTransient && compiled.m_FirstUse[use.m_Resource] == ordinal)
                    {
                        if (resource.m_Kind == RenderGraphResourceKind::Texture)
                        {
                            resource.m_OwnedTexture = device->CreateTexture(resource.m_TextureDesc);
                            resource.m_Resource = resource.m_OwnedTexture.Get();
                        }
                        else
                        {
                            resource.m_OwnedBuffer = device->CreateBuffer(resource.m_BufferDesc);
                            resource.m_Resource = resource.m_OwnedBuffer.Get();
                        }
                        if (resource.m_Resource == nullptr)
                        {
                            throw std::runtime_error("RenderGraph could not allocate " + resource.m_Name);
                        }
                        m_ResourceSlots.emplace(resource.m_Resource, use.m_Resource);
                        resource.m_CurrentAccess = resource.m_Resource->GetCurrentAccess();
                    }
                    if (use.m_Access == ResourceAccess::UnorderedAccess &&
                        resource.m_CurrentAccess == ResourceAccess::UnorderedAccess)
                    {
                        commandList.UnorderedAccessBarrier(*static_cast<IRHIBuffer*>(resource.m_Resource));
                    }
                    TransitionResource(commandList, resource, use.m_Access);
                }
                commandList.BeginDebugLabel(pass.GetName());
                WithRenderPass([&]() { ExecutePass(pass, commandList); },
                               [&]() { commandList.EndDebugLabel(); });
                for (const auto& use : pass.m_Uses)
                {
                    auto& resource = m_Resources[use.m_Resource];
                    if (resource.m_bTransient && compiled.m_LastUse[use.m_Resource] == ordinal)
                    {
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
        if (pass.m_Kind == PassKind::Compute)
        {
            RenderGraphComputeEncoder encoder(commandList, *this, pass.m_DeclaredWrites);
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
            RenderGraphRasterEncoder encoder(commandList, *this, pass.m_DeclaredReads, attachmentPipeline);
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
            });
            WithRenderPass(execute, [&]() { commandList.EndTextureRenderPass(); });
        }
    }

    void RenderGraphBuilder::TransitionResource(IRHICommandList& commandList, Resource& resource, ResourceAccess after)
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

    bool RenderGraphBuilder::IsDeclaredRead(
        const std::unordered_set<std::size_t>& declaredReads, const IRHIResource& resource) const
    {
        const auto slot = m_ResourceSlots.find(&resource);
        return slot != m_ResourceSlots.end() && declaredReads.contains(slot->second);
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
                    << (use.m_bDiscards ? " discard" : "") << '\n';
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
            if (slot.m_View != nullptr && !m_Graph.IsDeclaredRead(m_DeclaredReads, slot.m_View->GetTexture()))
            {
                throw std::invalid_argument("RenderGraph raster encoder received an undeclared sampled texture");
            }
        }
        m_Commands.SetMaterialBinding(binding);
    }

    void RenderGraphRasterEncoder::SetShadowMap(const IRHIShaderResourceView* view)
    {
        if (view != nullptr && !m_Graph.IsDeclaredRead(m_DeclaredReads, view->GetTexture()))
        {
            throw std::invalid_argument("RenderGraph raster encoder received an undeclared shadow map");
        }
        m_Commands.SetShadowMap(view);
    }

    void RenderGraphRasterEncoder::SetShadowMap(RenderGraphTextureHandle handle)
    {
        const auto index = m_Graph.Resolve(handle);
        if (!m_DeclaredReads.contains(index))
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
        if (view != nullptr && !m_Graph.IsDeclaredRead(m_DeclaredReads, view->GetTexture()))
            throw std::invalid_argument("RenderGraph raster encoder received an undeclared environment map");
        m_Commands.SetEnvironmentMap(view);
    }

    void RenderGraphRasterEncoder::DrawTonemap(
        RenderGraphTextureHandle color, const std::array<float, 4>& constants)
    {
        ValidateGraphicsPipeline(GraphicsPipeline::Surface);
        const auto index = m_Graph.Resolve(color);
        if (!m_DeclaredReads.contains(index))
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
        if (!m_Graph.IsDeclaredRead(m_DeclaredReads, buffer))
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
}
