#pragma once

#include "MeshBatch.h"
#include "ViewUniformData.h"

#include "RHIDevice.h"

namespace Ant::Render
{
    class BasePassProcessor final
    {
    public:
        bool Submit(
            Ant::RHI::IRHICommandList& commandList,
            const ViewUniformData& viewUniformData,
            const MeshBatch& batch) const;
    };
}
