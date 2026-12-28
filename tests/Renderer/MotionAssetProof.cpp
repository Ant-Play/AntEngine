#include "AntMeshLoader.h"
#include "Actor.h"
#include "World.h"
#include "D3D12RHI.h"
#include "GameplayData.h"
#include "RHI.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <span>
#include <stdexcept>
#include <vector>

#define NOMINMAX
#include <d3dcompiler.h>
#include <wrl/client.h>

namespace
{
    using namespace Ant;
    using namespace Ant::Asset;
    using namespace Ant::RHI;
    namespace fs = std::filesystem;
    using Vec = Ant::Math::Vector3;

    void Check(bool ok, const char* message)
    {
        if (!ok) throw std::runtime_error(message);
    }

    class SkinReadback
    {
        static constexpr std::size_t Count=1024;
        struct Vertex
        {
            float position[4];
            std::uint32_t joints[4];
            float weights[4];
        };
        static_assert(sizeof(Vertex)==48);
        struct Output { float x,y,z; };
        UniquePtr<IRHIDevice> device;
        UniquePtr<IRHIPipeline> kernel;

      public:
        explicit SkinReadback(const fs::path& source)
        {
            device=D3D12::CreateD3D12Device({.m_Backend=RHIBackendType::D3D12,
                .m_bEnableDebugLayer=true,.m_bRequireValidation=true});
            Check(device && device->IsValidationAvailable(),"D3D12 validation unavailable");
            Microsoft::WRL::ComPtr<ID3DBlob> code,diagnostic;
            if (FAILED(D3DCompileFromFile(source.c_str(),nullptr,D3D_COMPILE_STANDARD_FILE_INCLUDE,
                "Main","cs_5_0",D3DCOMPILE_ENABLE_STRICTNESS,0,&code,&diagnostic)))
                throw std::runtime_error(diagnostic ? static_cast<char*>(diagnostic->GetBufferPointer()) :
                                         "cannot compile skin readback");
            const std::span binary(static_cast<const std::byte*>(code->GetBufferPointer()),code->GetBufferSize());
            kernel=device->CreateComputePipeline({{binary},"Skin.PositionProbe"});
            Check(!!kernel,"cannot create skinning pipeline");
        }

        double Evaluate(const StaticMeshAsset& mesh, const MeshSkinPose& pose)
        {
            std::vector<Vertex> input(Count);
            MeshSkinPalette palette{};
            for (std::size_t j=0; j<pose.m_Matrices.size(); ++j)
                for (int r=0;r<4;++r)
                    for (int c=0;c<4;++c)
                        palette.m_Matrices[j][4*r+c]=float(pose.m_Matrices[j].At(r,c));
            for (std::size_t i=0;i<Count;++i)
            {
                const auto index=i*mesh.GetVertexCount()/Count;
                const auto point=mesh.GetVertices()[index].m_Position;
                const auto& skin=mesh.GetSkinVertices()[index];
                input[i].position[0]=float(point.X());
                input[i].position[1]=float(point.Y());
                input[i].position[2]=float(point.Z());
                std::copy(skin.m_Weights.begin(),skin.m_Weights.end(),input[i].weights);
                std::copy(skin.m_Joints.begin(),skin.m_Joints.end(),input[i].joints);
            }
            const BufferInitialData initial{input.data(),Count*sizeof(Vertex)};
            auto vertices=device->CreateBuffer({Count*sizeof(Vertex),BufferUsage::Storage,"Skin.Probe"},&initial);
            auto deformed=device->CreateBuffer({Count*sizeof(Output),BufferUsage::Storage,"Skin.Position"});
            auto host=device->CreateBuffer({Count*sizeof(Output),BufferUsage::HostRead,"Skin.Result"});
            Check(vertices && deformed && host,"cannot prepare GPU buffers");
            auto cmd=device->CreateCommandList();
            cmd->Begin();
            cmd->Transition({vertices.Get(),vertices->GetCurrentAccess(),ResourceAccess::ShaderResource});
            cmd->Transition({deformed.Get(),deformed->GetCurrentAccess(),ResourceAccess::UnorderedAccess});
            const std::array bindings{
                ShaderBinding{.m_Name="SkinPalette",.m_Constants=std::as_bytes(std::span(&palette,1))},
                ShaderBinding{.m_Name="Vertices",.m_Buffer=vertices.Get()},
                ShaderBinding{.m_Name="Deformed",.m_Buffer=deformed.Get()}};
            cmd->Dispatch({kernel.Get(),bindings,Count/64,1,1});
            cmd->Transition({deformed.Get(),ResourceAccess::UnorderedAccess,ResourceAccess::CopySource});
            cmd->CopyBuffer(*deformed,0,*host,0,Count*sizeof(Output));
            cmd->End();
            const auto fence=device->GetGraphicsQueue().Execute(*cmd);
            device->GetGraphicsQueue().WaitForIdle();
            std::vector<Output> out(Count);
            Check(host->ReadBytes(fence,0,std::as_writable_bytes(std::span(out))),"readback failed");
            double worst=0;
            for (std::size_t i=0;i<Count;++i)
            {
                const auto cpu=mesh.EvaluateSkinnedPosition(i*mesh.GetVertexCount()/Count,pose);
                const auto delta=(cpu-Vec(out[i].x,out[i].y,out[i].z)).Length();
                Check(std::isfinite(delta),"non-finite skinned position");
                worst=std::max(worst,delta);
            }
            const auto validation=device->CheckValidationErrors();
            if (!validation) throw std::runtime_error(validation.GetError());
            return worst;
        }
    };

    void VerifyPlayback(SharedPtr<const StaticMeshAsset> mesh, SharedPtr<const MotionSet> set)
    {
        Scene::World world;
        auto& actor=*world.ResolveActor(world.SpawnActor("Motion playback"));
        auto& component=actor.AddComponent<Scene::StaticMeshComponent>();
        Check(component.PlaySkinAnimation(mesh,0,0,0) && component.BindMotionSet(set),"cannot bind external skin");
        const auto walk=component.FindSkinClip("WalkInPlace").value();
        const auto idle=component.FindSkinClip("Idle").value();
        const auto work=component.FindSkinClip("ServeTray").value();
        world.BeginPlay();
        Check(component.SeekSkinAnimation(walk,0,false),"cannot select walk");
        component.SetPoseBudget(4,{});
        Check(!component.SetPlaybackRate(0) && component.SetPlaybackRate(2),"invalid playback rate");
        std::vector<std::string> events;
        for (int i=0; i<180; ++i)
        {
            world.Tick(1./60.);
            auto markers=component.TakeMotionEvents();
            events.insert(events.end(),markers.begin(),markers.end());
        }
        Check(events.size()==10,"unexpected number of step events under animation budget");
        for (std::size_t i=0; i<events.size(); ++i)
            Check(events[i]==(i%2 ? "RightFoot" : "LeftFoot"),"motion event order diverged");
        Check(component.GetPoseMeter().m_Samples==45 && component.GetPoseMeter().m_Skipped==135,
              "pose stride did not match the budget");
        component.SetPoseBudget(1,{});
        world.Tick(1./60.);
        const auto saved=component.GetPlaybackState().value();
        const auto held=component.GetSkinPose()->m_JointPositions;
        Check(component.SeekSkinAnimation(work,.81,true),"cannot hold a service pose");
        const auto revision=component.GetSkinPoseRevision();
        world.Tick(.25);
        Check(revision==component.GetSkinPoseRevision() && component.TakeMotionEvents().empty(),"held pose advanced");
        Check(component.RestorePlayback(saved),"failed to restore playback");
        const auto compare=[&](const std::vector<Vec>& positions) {
            double worst=0;
            for (std::size_t i=0; i<positions.size(); ++i)
                worst=std::max(worst,(component.GetSkinPose()->m_JointPositions[i]-positions[i]).Length());
            return worst;
        };
        Check(compare(held)<1e-6,"resume changed the sampled pose");
        Check(component.CrossFadeSkinAnimation(idle,.3),"walk to idle rejected");
        world.Tick(.14);
        const auto interrupted=component.GetSkinPose()->m_JointPositions;
        Check(component.CrossFadeSkinAnimation(work,.25),"interrupt rejected");
        world.Tick(.001);
        const auto jump=compare(interrupted);
        Check(jump<.001,"cross-fade interruption snapped to the dominant source clip");
        world.Tick(.30);
        Check(component.GetPlaybackState()->m_Target=="ServeTray","wrong animation after interruption");
        const auto foot=set->m_Feet.at(0);
        PoseControls plant{.m_Set=set.Get()};
        plant.m_Floor[0]=.036;
        const auto adjusted=mesh->EvaluateSkinPose(BindPoseClip,0,BindPoseClip,0,0,plant);
        const auto error=std::abs(adjusted->m_JointPositions[foot.m_Joint].Z()-foot.m_AnkleHeight-.036);
        Check(error<.001,"foot solver did not reach the raised tread");
        world.EndPlay();
        std::cout<<"MotionControl {\"events\":"<<events.size()<<",\"samples\":45,\"skipped\":135,"
                 <<"\"interruptionMeters\":"<<jump<<",\"footErrorMeters\":"<<error<<"}\n";
    }

    void Verify(const fs::path& project, const fs::path& folder, const std::string& file, SkinReadback& gpu)
    {
        const auto library=Game::Private::ReadMotionSources(folder,{file});
        const auto& [path,source]=*library.begin();
        Check(path.starts_with("asset://Game/"),"invalid mesh path");
        auto loaded=LoadAntMesh(project/"Content"/path.substr(13));
        if (!loaded.IsValid()) throw std::runtime_error(loaded.GetErrorMessage());
        const auto& mesh=loaded.GetAsset();
        Check(mesh.GetSkeleton()!=nullptr,"missing skeleton");
        const auto& rig=*mesh.GetSkeleton();
        const auto bound=source.Bind(rig);
        auto curves=*bound;
        curves.m_bLockPlanarRoot=false;
        curves.m_Layer.reset();
        double peakJoint=0,peakGpu=0,peakSkin=0;
        std::size_t poses=0;
        for (std::size_t i=0; i<curves.m_Clips.size(); ++i)
        {
            const auto& clip=curves.m_Clips[i];
            const auto found=std::ranges::find(rig.m_Clips,clip.m_Name,&MeshAnimationClip::m_Name);
            Check(found!=rig.m_Clips.end(),"broken clip reference after import");
            const auto original=static_cast<std::size_t>(found-rig.m_Clips.begin());
            for (int step=0; step<=32; ++step)
            {
                const auto time=clip.m_Duration*step/32.;
                const auto reference=mesh.EvaluateSkinPose(original,time,original,time,0);
                const auto test=mesh.EvaluateSkinPose(i,time,i,time,0,{.m_Set=&curves});
                Check(reference && test,"joint evaluation failed");
                for (std::size_t joint=0; joint<rig.m_Joints.size(); ++joint)
                    peakJoint=std::max(peakJoint,(reference->m_JointPositions[joint]-test->m_JointPositions[joint]).Length());
                for (std::size_t j=0; j<mesh.GetVertexCount(); j+=std::max<std::size_t>(1,mesh.GetVertexCount()/128))
                    peakSkin=std::max(peakSkin,(mesh.EvaluateSkinnedPosition(j,*reference)-
                                                mesh.EvaluateSkinnedPosition(j,*test)).Length());
                if (step==0 || step==13) peakGpu=std::max(peakGpu,gpu.Evaluate(mesh,*test));
                ++poses;
            }
        }
        std::cout<<"MotionProof {\"skin\":\""<<file<<"\",\"joints\":"<<rig.m_Joints.size()
                 <<",\"poses\":"<<poses<<",\"gpuVertices\":"<<2048*curves.m_Clips.size()
                 <<",\"maxJointMeters\":"<<peakJoint<<",\"maxSkinMeters\":"<<peakSkin
                 <<",\"maxGpuMeters\":"<<peakGpu<<"}\n";
        Check(peakGpu<.00001 && peakSkin<.001 && peakJoint<.001,"skinning or clip precision exceeded budget");
        if (file=="Nora.antskin")
            VerifyPlayback(MakeShared<StaticMeshAsset>(loaded.TakeAsset()),bound);
    }
}

int main(int argc,char** argv) try
{
    if (argc!=3) throw std::runtime_error("AntMotionProof <engine-root> <external-Game-folder>");
    const auto root=fs::absolute(argv[1]);
    SkinReadback gpu(root/"tests/Renderer/SkinReadback.ash");
    const auto town=root/"Samples/AlderCreek";
    for (const auto* file : {"Nora.antskin","June.antskin","Tess.antskin","Jean.antskin","Iris.antskin"})
        Verify(town,town/"Game",file,gpu);
    Verify(root/"Samples/RepairStation",fs::absolute(argv[2]),"T07.antskin",gpu);
    return 0;
}
catch (const std::exception& e)
{
    std::cerr<<e.what()<<'\n';
    return 1;
}
