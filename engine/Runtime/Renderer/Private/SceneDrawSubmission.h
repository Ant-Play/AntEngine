#pragma once

#include "LightingSettings.h"
#include "MaterialRenderResource.h"
#include "PrimitiveUniformData.h"
#include "SceneRenderer.h"
#include "StaticMeshRenderResource.h"
#include "ViewUniformData.h"
#include <utility>

namespace Ant::Render
{
    struct SceneEnvironmentTexture
    {
        explicit SceneEnvironmentTexture(Ant::UniquePtr<Ant::RHI::IRHITexture> texture)
            : m_Texture(std::move(texture))
        {
        }

        Ant::UniquePtr<Ant::RHI::IRHITexture> m_Texture;
    };

    class SceneDrawSubmission final
    {
      public:
        void Prepare(const RenderScene&, const RenderCamera&, bool cull,
                     Ant::Math::Vector3 previousOrigin, Ant::Scene::ActorHandle selection,
                     ForwardLightUniformData light,
                     const Ant::Scene::DirectionalShadowSettings& shadow,
                     VisiblePrimitiveList& visible);
        void SetOutput(Ant::SharedPtr<const SceneEnvironmentTexture> environment, bool hdr, float exposure);
        void AddPasses(RenderGraphBuilder&, const SceneBasePassGraphDesc&,
                       const Ant::SharedPtr<SceneDrawSubmission>& owner);
        void DrawBase(Ant::RHI::IRHIGraphicsEncoder&);
        void DisplayShadowMap(Ant::SharedPtr<StaticMeshRenderResource> triangle);
        SceneRenderStats m_Stats;

      private:
        struct BasePacket
        {
            Ant::SharedPtr<StaticMeshRenderResource> m_Mesh;
            Ant::SharedPtr<MaterialRenderResource> m_Material;
            Ant::SharedPtr<const Ant::RHI::MeshSkinPalette> m_SkinPalette;
            std::uint32_t m_FirstIndex = 0;
            std::uint32_t m_IndexCount = 0;
            PrimitiveUniformData m_Primitive;
        };
        struct ShadowPacket
        {
            Ant::SharedPtr<StaticMeshRenderResource> m_Mesh;
            Ant::Math::Matrix4x4 m_LocalToRender;
            Ant::SharedPtr<const Ant::RHI::MeshSkinPalette> m_SkinPalette;
        };
        void DrawShadow(Ant::RHI::IRHIGraphicsEncoder&);
        void DeclareInputs(RenderGraphBuilder&, RenderGraphRasterPassDesc&, bool depthOnly);
        std::vector<BasePacket> m_Visible;
        std::vector<ShadowPacket> m_Casters;
        std::vector<Ant::RHI::IRHIBuffer*> m_BufferScratch;
        std::vector<Ant::RHI::IRHITexture*> m_TextureScratch;
        ViewUniformData m_View;
        ForwardLightUniformData m_Light;
        std::uint32_t m_ShadowResolution = 0;
        Ant::SharedPtr<const SceneEnvironmentTexture> m_Environment;
        float m_Exposure = 0;
    };
} // namespace Ant::Render
