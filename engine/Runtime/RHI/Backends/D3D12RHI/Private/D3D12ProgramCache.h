#pragma once

#include "D3D12ProgrammablePipeline.h"
#include "RHIDevice.h"

#include <algorithm>
#include <list>
#include <mutex>

namespace Ant::D3D12
{
    // Device-local immutable pipeline objects. No scene resources, GPU
    // descriptors, constant buffers or command-list state are shared here.
    class D3D12ProgramCache final
    {
        static constexpr std::size_t MaxEntries=64;
        static constexpr std::size_t MaxKeyBytes=8u*1024*1024;

        struct Entry
        {
            D3D12ProgrammablePipeline pipeline;
            std::vector<std::byte> shader,pixel;
            std::vector<RHI::VertexElement> elements;
            RHI::Format color=RHI::Format::Unknown,depth=RHI::Format::Unknown;
            RHI::CullMode cull=RHI::CullMode::Back;
            bool depthWrite=false,blend=false;

            Entry(const D3D12ProgrammablePipeline& compiled,const RHI::ComputePipelineDesc& desc)
                : pipeline(compiled),shader(desc.m_Shader.m_Bytes.begin(),desc.m_Shader.m_Bytes.end()) {}

            Entry(const D3D12ProgrammablePipeline& compiled,const RHI::GraphicsPipelineDesc& desc)
                : pipeline(compiled),
                  shader(desc.m_VertexShader.m_Bytes.begin(),desc.m_VertexShader.m_Bytes.end()),
                  pixel(desc.m_PixelShader.m_Bytes.begin(),desc.m_PixelShader.m_Bytes.end()),
                  elements(desc.m_VertexElements.begin(),desc.m_VertexElements.end()),
                  color(desc.m_ColorFormat),depth(desc.m_DepthFormat),cull(desc.m_CullMode),
                  depthWrite(desc.m_bDepthWrite),blend(desc.m_bPremultipliedAlpha) {}

            // Compare the exact inputs, never just a human-readable label or
            // borrowed bytecode pointer. Hot reload replaces bytecode in place.
            bool Matches(const RHI::ComputePipelineDesc& desc) const
            {
                return pipeline.IsCompute() && pipeline.GetDebugName()==desc.m_DebugName &&
                    std::ranges::equal(shader,desc.m_Shader.m_Bytes);
            }

            bool Matches(const RHI::GraphicsPipelineDesc& desc) const
            {
                const auto sameElement=[](const RHI::VertexElement& a,const RHI::VertexElement& b) {
                    return a.m_Semantic==b.m_Semantic && a.m_SemanticIndex==b.m_SemanticIndex &&
                        a.m_Format==b.m_Format && a.m_ByteOffset==b.m_ByteOffset;
                };
                return !pipeline.IsCompute() && pipeline.GetDebugName()==desc.m_DebugName &&
                    color==desc.m_ColorFormat && depth==desc.m_DepthFormat &&
                    depthWrite==desc.m_bDepthWrite && cull==desc.m_CullMode && blend==desc.m_bPremultipliedAlpha &&
                    std::ranges::equal(elements,desc.m_VertexElements,sameElement) &&
                    std::ranges::equal(shader,desc.m_VertexShader.m_Bytes) &&
                    std::ranges::equal(pixel,desc.m_PixelShader.m_Bytes);
            }

            std::size_t Bytes() const noexcept
            {
                auto total=shader.capacity()+pixel.capacity()+sizeof(RHI::VertexElement)*elements.capacity()+
                           pipeline.GetDebugName().size();
                for(const auto& field:elements) total+=field.m_Semantic.capacity();
                return total;
            }
        };

    public:
        template<class Description>
        Ant::UniquePtr<RHI::IRHIPipeline> Acquire(ID3D12Device& device,const Description& description,
            D3D12PipelineLibrary* library = nullptr)
        {
            const auto same=[&](const Entry& entry){return entry.Matches(description);};
            {
                std::lock_guard lock(m_Mutex);
                const auto found=std::ranges::find_if(m_Entries,same);
                if(found!=m_Entries.end())
                {
                    ++m_Stats.m_Hits;
                    m_Entries.splice(m_Entries.begin(),m_Entries,found);
                    // Each caller keeps its own RHI wrapper. ComPtr retains
                    // the native PSO, signature and indirect draw signatures.
                    return Ant::MakeUnique<D3D12ProgrammablePipeline>(found->pipeline);
                }
                ++m_Stats.m_Misses;
            }

            // Native creation can be slow. Independent precaching jobs must not
            // serialize on the cache lock. Never publish a failed creation.
            auto created=Ant::MakeUnique<D3D12ProgrammablePipeline>(device,description,library);
            Entry candidate(*created,description);
            const auto size=candidate.Bytes();
            if(size<=MaxKeyBytes)
            {
                std::lock_guard lock(m_Mutex);
                if(!std::ranges::any_of(m_Entries,same))
                {
                    m_Entries.push_front(std::move(candidate));
                    m_Stats.m_KeyBytes+=size;
                    while(m_Entries.size()>MaxEntries || m_Stats.m_KeyBytes>MaxKeyBytes)
                    {
                        m_Stats.m_KeyBytes-=m_Entries.back().Bytes();
                        m_Entries.pop_back();
                        ++m_Stats.m_Evictions;
                    }
                }
            }
            return created;
        }

        RHI::ProgramPipelineStats Stats() const
        {
            std::lock_guard lock(m_Mutex);
            auto result=m_Stats;
            result.m_Entries=m_Entries.size();
            return result;
        }

    private:
        mutable std::mutex m_Mutex;
        std::list<Entry> m_Entries;
        RHI::ProgramPipelineStats m_Stats;
    };
}
