#pragma once

#include "RenderGraphPass.h"
#include "RenderCpuTrace.h"
#include "RenderGraphTransientPool.h"

#include <limits>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Ant::Render
{
    struct RenderGraphPlacement
    {
        std::size_t m_Resource = 0;
        std::size_t m_FirstUse = 0;
        std::size_t m_LastUse = 0;
        std::uint64_t m_Offset = 0;
        std::uint64_t m_Bytes = 0;
        std::uint64_t m_Alignment = 0;
        RHI::TransientHeapClass m_HeapClass = RHI::TransientHeapClass::Mixed;
        std::optional<std::size_t> m_AliasBefore;
    };

    class RenderGraphBuilder final
    {
    public:
        explicit RenderGraphBuilder(std::string name, RenderGraphTransientPool* transientPool = nullptr);
        RenderGraphBuilder(const RenderGraphBuilder&) = delete;
        RenderGraphBuilder& operator=(const RenderGraphBuilder&) = delete;

        [[nodiscard]] RenderGraphTextureHandle ImportTexture(RenderGraphTextureImportDesc desc);
        [[nodiscard]] RenderGraphBufferHandle ImportBuffer(RenderGraphBufferImportDesc desc);
        [[nodiscard]] RenderGraphSwapChainHandle ImportSwapChain(RenderGraphSwapChainImportDesc desc);
        [[nodiscard]] RenderGraphTextureHandle CreateTexture(Ant::RHI::TextureDesc desc);
        [[nodiscard]] RenderGraphBufferHandle CreateBuffer(Ant::RHI::BufferDesc desc);

        void AddRasterPass(RenderGraphRasterPassDesc desc, RenderGraphPassExecute execute);
        // Native UI adapters use this explicit boundary and declare their graph inputs.
        void AddExternalRasterPass(
            RenderGraphRasterPassDesc desc,
            RenderGraphPassExecute draw,
            RenderGraphExternalRasterExecute external);
        void AddComputePass(RenderGraphComputePassDesc desc, RenderGraphComputeExecute execute);
        void AddBufferCopyPass(RenderGraphBufferCopyDesc desc);
        void Execute(Ant::RHI::IRHICommandList& commandList);
        void Execute(Ant::RHI::IRHIDevice& device, Ant::RHI::IRHICommandList& commandList);
        void Reset();

        // Optional CPU recording spans. Detached by Reset, never needed for execution.
        void SetCpuTrace(std::vector<RenderCpuEvent>* events) noexcept { m_Trace = events; }
        [[nodiscard]] RenderCpuScope Trace(std::string_view name) const { return {m_Trace, name}; }

        [[nodiscard]] std::string Dump() const;
        [[nodiscard]] std::string DumpJson() const;
        [[nodiscard]] const std::string& GetName() const noexcept;
        [[nodiscard]] std::size_t GetPassCount() const noexcept;
        [[nodiscard]] double GetCompileMilliseconds() const noexcept { return m_CompileMilliseconds; }
        [[nodiscard]] std::span<const RenderGraphPlacement> GetTransientPlacements() const noexcept { return m_Placements; }

    private:
        friend class RenderGraphRasterEncoder;
        friend class RenderGraphComputeEncoder;

        std::vector<RenderCpuEvent>* m_Trace = nullptr;

        static constexpr std::size_t NoPass = std::numeric_limits<std::size_t>::max();

        struct Resource
        {
            RenderGraphResourceKind m_Kind = RenderGraphResourceKind::Texture;
            std::string m_Name;
            Ant::RHI::IRHIResource* m_Resource = nullptr;
            Ant::RHI::IRHISwapChain* m_SwapChain = nullptr;
            Ant::RHI::TextureDesc m_TextureDesc;
            Ant::RHI::BufferDesc m_BufferDesc;
            Ant::RHI::ResourceAccess m_InitialAccess = Ant::RHI::ResourceAccess::Unknown;
            Ant::RHI::ResourceAccess m_FinalAccess = Ant::RHI::ResourceAccess::Unknown;
            Ant::RHI::ResourceAccess m_CurrentAccess = Ant::RHI::ResourceAccess::Unknown;
            std::vector<RHI::ResourceAccess> m_CurrentMipAccess;
            Ant::RHI::UploadDependency m_UploadDependency;
            Ant::UniquePtr<Ant::RHI::IRHITexture> m_OwnedTexture;
            Ant::UniquePtr<Ant::RHI::IRHIBuffer> m_OwnedBuffer;
            std::uint32_t m_Generation = 1;
            bool m_bTransient = false;
        };

        struct ResourceUse
        {
            std::size_t m_Resource;
            Ant::RHI::ResourceAccess m_Access;
            bool m_bReads;
            bool m_bWrites;
            bool m_bDiscards = false;
            std::uint64_t m_Begin = 0;
            std::uint64_t m_End = 0;
            std::size_t m_NextUse = NoPass;
        };

        enum class PassKind
        {
            Raster,
            Copy,
            Compute,
        };

        struct Pass
        {
            RenderGraphRasterPassDesc m_Raster;
            RenderGraphPassExecute m_Execute;
            RenderGraphExternalRasterExecute m_ExternalExecute;
            RenderGraphBufferCopyDesc m_Copy;
            std::vector<ResourceUse> m_Uses;
            // Large passes use a linked list per resource, preserving declaration order.
            std::vector<std::size_t> m_FirstUseByResource;
            RenderGraphComputePassDesc m_Compute;
            RenderGraphComputeExecute m_ComputeExecute;
            std::unordered_set<std::size_t> m_DeclaredWrites;
            PassKind m_Kind = PassKind::Raster;

            [[nodiscard]] const std::string& GetName() const noexcept;
            [[nodiscard]] const char* GetKindName() const noexcept;
        };

        struct Compiled
        {
            std::vector<std::vector<std::size_t>> m_DependsOn;
            std::vector<std::size_t> m_Order;
            std::vector<std::size_t> m_FirstUse;
            std::vector<std::size_t> m_LastUse;
        };

        struct PlacedResource
        {
            RHI::IRHITransientHeap* m_Heap = nullptr;
            Ant::UniquePtr<RHI::IRHIResource> m_Resource;
            std::optional<std::size_t> m_AliasBefore;
        };

        template <RenderGraphResourceKind Kind>
        [[nodiscard]] std::size_t Resolve(RenderGraphHandle<Kind> handle) const;
        template <RenderGraphResourceKind Kind>
        [[nodiscard]] RenderGraphHandle<Kind> MakeHandle(std::size_t index) const;

        void RequireMutable() const;
        [[nodiscard]] std::size_t ImportResource(Resource resource);
        [[nodiscard]] Compiled Compile() const;
        [[nodiscard]] std::vector<PlacedResource> AllocatePlacements(RHI::IRHIDevice& device,
            RHI::IRHICommandList& commands, const Compiled& compiled);
        [[nodiscard]] std::uint64_t GetResourceExtent(std::size_t resource) const noexcept;
        void AddDeclaredUse(Pass& pass, ResourceUse use) const;
        void AddRangedUses(Pass& pass, std::span<const RenderGraphTextureUse> textures,
            std::span<const RenderGraphBufferUse> buffers, bool raster) const;
        [[nodiscard]] std::size_t FindBufferUse(std::size_t pass, RenderGraphBufferHandle handle,
            RHI::ResourceAccess access, RHI::BufferRange range) const;
        [[nodiscard]] std::size_t FindTextureUse(std::size_t pass, RenderGraphTextureHandle handle,
            RHI::ResourceAccess access, RHI::TextureSubresourceRange range) const;
        [[nodiscard]] std::size_t FindUse(std::size_t pass, std::size_t resource, RHI::ResourceAccess access,
            std::uint64_t begin, std::uint64_t count) const;
        [[nodiscard]] std::vector<RHI::ShaderBinding> ResolveBindings(std::size_t pass,
            const RHI::IRHIPipeline& pipeline, std::span<const RenderGraphShaderBinding> bindings) const;
        void ExecuteInternal(Ant::RHI::IRHIDevice* device, Ant::RHI::IRHICommandList& commandList);
        void ExecutePass(const Pass& pass, Ant::RHI::IRHICommandList& commandList) const;
        [[nodiscard]] bool IsDeclaredRead(std::size_t pass, std::size_t index) const;
        [[nodiscard]] bool IsDeclaredRead(std::size_t pass, const Ant::RHI::IRHIResource& resource) const;
        [[nodiscard]] static RHI::ResourceAccess GetTextureMipAccess(const Resource& resource, std::uint32_t mip) noexcept;
        void TransitionResource(
            Ant::RHI::IRHICommandList& commandList,
            Resource& resource,
            Ant::RHI::ResourceAccess after,
            RHI::TextureSubresourceRange range = {});

        std::string m_Name;
        RenderGraphTransientPool* m_TransientPool = nullptr;
        std::vector<Resource> m_Resources;
        std::vector<Pass> m_Passes;
        std::vector<RenderGraphPlacement> m_Placements;
        std::unordered_map<const Ant::RHI::IRHIResource*, std::size_t> m_ResourceSlots;
        std::unordered_map<const Ant::RHI::IRHISwapChain*, std::size_t> m_SwapChainSlots;
        const std::uint64_t m_Owner;
        std::uint64_t m_Epoch = 1;
        bool m_bExecuting = false;
        bool m_bExecuted = false;
        double m_CompileMilliseconds = 0;
    };
}
