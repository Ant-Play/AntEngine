#pragma once

#include "RenderGraphPass.h"

#include <limits>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Ant::Render
{
    class RenderGraphBuilder final
    {
    public:
        explicit RenderGraphBuilder(std::string name);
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

        [[nodiscard]] std::string Dump() const;
        [[nodiscard]] std::string DumpJson() const;
        [[nodiscard]] const std::string& GetName() const noexcept;
        [[nodiscard]] std::size_t GetPassCount() const noexcept;
        [[nodiscard]] double GetCompileMilliseconds() const noexcept { return m_CompileMilliseconds; }

    private:
        friend class RenderGraphRasterEncoder;
        friend class RenderGraphComputeEncoder;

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
            std::unordered_set<std::size_t> m_DeclaredReads;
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

        template <RenderGraphResourceKind Kind>
        [[nodiscard]] std::size_t Resolve(RenderGraphHandle<Kind> handle) const;
        template <RenderGraphResourceKind Kind>
        [[nodiscard]] RenderGraphHandle<Kind> MakeHandle(std::size_t index) const;

        void RequireMutable() const;
        [[nodiscard]] std::size_t ImportResource(Resource resource);
        [[nodiscard]] Compiled Compile() const;
        void ExecuteInternal(Ant::RHI::IRHIDevice* device, Ant::RHI::IRHICommandList& commandList);
        void ExecutePass(const Pass& pass, Ant::RHI::IRHICommandList& commandList) const;
        [[nodiscard]] bool IsDeclaredRead(
            const std::unordered_set<std::size_t>& declaredReads, const Ant::RHI::IRHIResource& resource) const;
        void TransitionResource(
            Ant::RHI::IRHICommandList& commandList,
            Resource& resource,
            Ant::RHI::ResourceAccess after);

        std::string m_Name;
        std::vector<Resource> m_Resources;
        std::vector<Pass> m_Passes;
        std::unordered_map<const Ant::RHI::IRHIResource*, std::size_t> m_ResourceSlots;
        std::unordered_map<const Ant::RHI::IRHISwapChain*, std::size_t> m_SwapChainSlots;
        const std::uint64_t m_Owner;
        std::uint64_t m_Epoch = 1;
        bool m_bExecuting = false;
        bool m_bExecuted = false;
        double m_CompileMilliseconds = 0;
    };
}
