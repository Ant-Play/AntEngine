#include "SceneDrawSubmission.h"
#include "ShaderArtifact.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>

namespace Ant::Render
{
    using namespace Ant::RHI;

    EditorGridPipeline::EditorGridPipeline(IRHIDevice& device)
    {
        const auto vs=LoadBuiltinShaderBytecode(BuiltinShader::TonemapVertex);
        const auto ps=LoadBuiltinShaderBytecode(BuiltinShader::EditorGridPixel);
        m_Pipeline=device.CreateGraphicsPipeline({
            .m_VertexShader={std::as_bytes(std::span(vs))},
            .m_PixelShader={std::as_bytes(std::span(ps))},
            .m_ColorFormat=Format::B8G8R8A8Unorm,.m_bDepthWrite=false,
            .m_CullMode=CullMode::None,.m_DebugName="Editor.Grid",
            .m_bPremultipliedAlpha=true});
        if(!m_Pipeline) throw std::runtime_error("could not create editor grid pipeline");
    }

    void SceneDrawSubmission::AddEditorGrid(RenderGraphBuilder& graph,RenderGraphTextureHandle depth,
        const SceneBasePassGraphDesc& view,const Ant::SharedPtr<SceneDrawSubmission>& owner)
    {
        using namespace Ant::Math;
        const auto& camera=*view.m_ViewOverride;
        const auto& world=camera.m_WorldTransform;
        const auto eye=world.GetLocation();
        const auto& projection=camera.m_ProjectionMatrix;
        const auto& vp=view.m_Viewport;
        if(std::abs(eye.Z())<1.e-5 || vp.m_Width<1 || vp.m_Height<1 ||
           projection.At(2,3)!=1 || projection.At(3,3)!=0 ||
           projection.At(0,0)<=0 || projection.At(1,1)<=0) return;
        const double height=std::max(.05,std::abs(eye.Z()));
        const double scale=std::clamp(double(view.m_GridPixelScale),.5,3.);
        // Use powers of five so every fifth line remains stationary at
        // the transition between two levels of the adaptive grid.
        const double desired=18*scale*2*height/(vp.m_Height*projection.At(1,1));
        const double step=view.m_GridSpacing>0 ? view.m_GridSpacing :
            std::pow(5.,std::round(std::log(std::clamp(desired,.001,1.e6))/std::log(5.)));
        const auto right=world.TransformVector(Vector3::UnitX())/projection.At(0,0);
        const auto up=world.TransformVector(Vector3::UnitY())/projection.At(1,1);
        const auto forward=world.TransformVector(Vector3::UnitZ());
        // Draw at the stable pixel centre, but compare against the ray
        // actually used by the jittered depth prepass. For z=0, NDC
        // depth is P22 - P32 * ray.z / eye.z, affine in screen XY.
        const double deltaZ=2.*(m_View.m_TemporalJitterY*up.Z()/vp.m_Height-
                                m_View.m_TemporalJitterX*right.Z()/vp.m_Width);
        const double depthScale=projection.At(2,2)-projection.At(3,2)*deltaZ/eye.Z();
        // Retain fine grid phases far from the origin. Axis coverage uses
        // the actual origin and falls away long before float precision matters.
        const std::array<float,24> constants{
            float(std::remainder(eye.X(),25*step)),float(std::remainder(eye.Y(),25*step)),float(eye.Z()),float(step),
            float(right.X()),float(right.Y()),float(right.Z()),2.f/vp.m_Width,
            float(up.X()),float(up.Y()),float(up.Z()),2.f/vp.m_Height,
            float(forward.X()),float(forward.Y()),float(forward.Z()),float(depthScale),
            float(projection.At(3,2)),float(eye.X()),float(eye.Y()),float(scale),
            std::clamp(view.m_GridOpacity,.1f,1.6f),1.4f,11.5f,0.f};
        static_assert(sizeof(constants)==96);
        RenderGraphRasterPassDesc pass{.m_Name="Editor.ConstructionGrid"};
        pass.m_ColorTarget=view.m_ColorTarget;
        pass.m_ReadTextures.push_back(depth);
        pass.m_ColorLoad=AttachmentLoadOp::Load;
        pass.m_Viewport=vp;
        graph.AddRasterPass(std::move(pass),[owner,depth,constants](RenderGraphRasterEncoder& encoder){
            const std::array bindings{
                RenderGraphShaderBinding{.m_Name="GridView",.m_Constants=std::as_bytes(std::span(constants))},
                RenderGraphShaderBinding{.m_Name="GridDepth",.m_Texture=depth}};
            encoder.DrawProgrammable({.m_Pipeline=owner->m_GridPipeline->m_Pipeline.Get(),.m_Bindings=bindings,.m_VertexCount=3});
            owner->m_Stats.m_bEditorGrid=true;
        });
    }
}
