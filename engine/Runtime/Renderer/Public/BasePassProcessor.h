#pragma once

#include "ForwardLightUniformData.h"
#include "MeshBatch.h"
#include "ViewUniformData.h"

#include "RHIDevice.h"

namespace Ant::Render
{
    class BasePassProcessor final
    {
    public:
        bool Submit(
            Ant::RHI::IRHIGraphicsEncoder& commandList,
            const ViewUniformData& viewUniformData,
            const ForwardLightUniformData& forwardLightUniformData,
            const MeshBatch& batch) const;
        // Reuse the immutable view and lighting payload across a run of packets.
        bool BindPrepared(Ant::RHI::IRHIGraphicsEncoder& commandList, Ant::RHI::MeshUniformData& uniforms,
                          const MeshBatch& batch) const;
        bool Bind(Ant::RHI::IRHIGraphicsEncoder& commandList,
            const ViewUniformData& viewUniformData,
            const ForwardLightUniformData& forwardLightUniformData,
            const MeshBatch& batch) const;
    };
}
