#pragma once

#include "ForwardLightUniformData.h"
#include "MeshShaderLayout.h"
#include "RenderGraphPass.h"

namespace Ant::Render
{
    class DaylightSky final
    {
      public:
        explicit DaylightSky(Ant::RHI::IRHIDevice&, bool bPhotographed = false);
        void Draw(RenderGraphRasterEncoder&, const DaylightSkyShaderConstants&, RenderGraphTextureHandle environment = {}) const;

      private:
        Ant::UniquePtr<Ant::RHI::IRHIPipeline> m_Pipeline;
        Ant::UniquePtr<Ant::RHI::IRHISampler> m_Sampler;
    };

    [[nodiscard]] DaylightSkyShaderConstants BuildDaylightSkyConstants(
        const Ant::Math::Matrix4x4& relativeViewProjection, const DaylightSettings&) noexcept;
}
