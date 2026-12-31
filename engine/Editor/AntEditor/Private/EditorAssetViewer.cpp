#include "EditorAssetViewer.h"
#include "EditorStudioGeometry.h"

#include "Actor.h"
#include "CameraComponent.h"
#include "EditorPlacement.h"
#include "DirectionalLightComponent.h"
#include "EditorContext.h"
#include "MaterialAsset.h"
#include "IO/AtomicFileWriter.h"
#include "AssetSerializer.h"
#include "SkyLightComponent.h"
#include "StaticMeshAsset.h"
#include "StaticMeshComponent.h"
#include "TextureAsset.h"
#include "World.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <utility>

namespace Ant::Editor
{
    using namespace Ant::Asset;
    using namespace Ant::Math;
    using namespace Ant::Scene;

    namespace
    {
        // The curved floor and wall receive the same light as the subject.
        Ant::SharedPtr<StaticMeshAsset> StudioSweep()
        {
            constexpr int segments=128;
            std::vector<StaticMeshVertex> verts;
            std::vector<std::uint32_t> indices;
            const auto ring=[&](double radius,double height,double angle) {
                for (int i=0;i<segments;++i)
                {
                    const auto phase=2*std::numbers::pi*i/segments;
                    const auto x=std::cos(phase),y=std::sin(phase);
                    verts.push_back({{x*radius,y*radius,height},{x*.5+.5,y*.5+.5},
                        {-x*std::sin(angle),-y*std::sin(angle),std::cos(angle)},{-y,x,0,1}});
                }
            };
            ring(3.25,0,0);
            for(int i=1;i<=16;++i)
            {
                const auto angle=std::numbers::pi*i/32.;
                ring(3.25+2.5*std::sin(angle),2.5*(1.-std::cos(angle)),angle);
            }
            ring(5.75,3.5,std::numbers::pi*.5);
            for(std::uint32_t k=1;k<segments-1;++k)
                indices.insert(indices.end(),{0,k,k+1});
            for(std::uint32_t row=0;row<17;++row)
                for(std::uint32_t i=0;i<segments;++i)
                {
                    const auto a=row*segments+i,b=row*segments+(i+1)%segments;
                    indices.insert(indices.end(),{a,a+segments,b,b,a+segments,b+segments});
                }
            auto asset=Ant::MakeShared<StaticMeshAsset>(std::move(verts),std::move(indices));
            if(!asset->Validate().IsValid()) throw std::runtime_error("Invalid asset studio surface");
            return asset;
        }

        // Smooth, seam-split UV sphere in the material viewer's private
        // geometry namespace. Even an empty project can inspect materials.
        Ant::SharedPtr<StaticMeshAsset> MaterialSphere()
        {
            constexpr int rings=64, sides=128;
            std::vector<StaticMeshVertex> vertices;
            std::vector<std::uint32_t> indices;
            vertices.reserve((rings+1)*(sides+1));
            for (int j=0;j<=rings;++j)
            {
                const double v=double(j)/rings;
                const double radius=std::sin(v*std::numbers::pi), z=std::cos(v*std::numbers::pi);
                for (int i=0;i<=sides;++i)
                {
                    const double u=double(i)/sides;
                    const double x=std::cos(2*u*std::numbers::pi), y=std::sin(2*u*std::numbers::pi);
                    const Vector3 n{radius*x,radius*y,z};
                    vertices.push_back({n,{u,v},n,{-y,x,0,-1}});
                    if (j && i)
                    {
                        const auto b=static_cast<std::uint32_t>(vertices.size()-1);
                        const auto a=b-sides-1;
                        if (j!=1) indices.insert(indices.end(),{a-1,b-1,a});
                        if (j!=rings) indices.insert(indices.end(),{a,b-1,b});
                    }
                }
            }
            auto shape=Ant::MakeShared<StaticMeshAsset>(std::move(vertices),std::move(indices));
            if (!shape->Validate().IsValid()) throw std::runtime_error("Invalid material preview geometry");
            return shape;
        }
    }

    struct EditorAssetViewer::Session final : IRenderAssetResolver
    {
        explicit Session(AssetManager& assets) : manager(assets) {}
        ~Session() override
        {
            if (acquired.IsValid()) (void)manager.Release(acquired);
        }

        AssetManager& manager;
        AssetHandle acquired;
        EditorAssetEntry entry;
        Ant::SharedPtr<StaticMeshAsset> mesh,studio;
        Ant::SharedPtr<MaterialAsset> material,original;
        // Additional leases belong to the preview only. The original's textures are held by acquired.
        struct Lease
        {
            explicit Lease(AssetManager& owner):manager(owner) {}
            ~Lease() {if(handle.IsValid()) (void)manager.Release(handle);}
            AssetManager& manager;
            AssetHandle handle;
        };
        std::array<Ant::SharedPtr<Lease>,3> leases;
        MaterialOverride inherit=MaterialOverride::None;
        std::string fingerprint;
        std::string graph,originalGraph;
        std::uint64_t previewRevision=0;
        Ant::SharedPtr<TextureAsset> texture;
        Ant::Scene::World world;
        Ant::Render::RenderCamera camera;
        DirectionalLightComponent* light=nullptr;
        SkyLightComponent* ambient=nullptr;
        MaterialShape shape=MaterialShape::Sphere;
        StudioLight rig=StudioLight::Neutral;
        AssetReference custom;
        double keyHeight=1.12;
        StaticMeshComponent* model=nullptr;
        StaticMeshComponent* floor=nullptr;
        bool showFloor=true;
        struct User { ActorHandle actor; std::string label; };
        std::vector<User> users;
        bool inLevel=false,compareSaved=false;
        struct LevelView
        {
            Vector3 pivot{};
            Quaternion rotation=Quaternion::Identity();
            double distance=6.,fov=60.,nearPlane=.05,farPlane=1000.;
            std::optional<std::size_t> user;
        } levelView;
        Vector3 center{},offset{};
        double radius=1,seconds=0;
        std::size_t clip=BindPoseClip;

        // The preview world has its own typed geometry slots. Project
        // material and texture dependencies keep their managed acquisitions.
        static constexpr AssetHandle SubjectSlot{0,1},StudioSlot{1,1};
        Ant::SharedPtr<StaticMeshAsset> ResolveStaticMesh(AssetHandle handle) const noexcept override
        {
            if(handle==SubjectSlot) return mesh;
            if(handle==StudioSlot) return studio;
            return nullptr;
        }
        AssetHandle ResolveMeshSectionMaterial(AssetHandle handle,std::size_t section) const noexcept override
        {
            return handle==SubjectSlot && !material ?
                manager.ResolveMeshSectionMaterial(acquired,section) : AssetHandle{};
        }
        Ant::SharedPtr<MaterialAsset> ResolveMaterial(AssetHandle handle) const noexcept override
        {
            if(material && acquired==handle) return compareSaved?original:material;
            return manager.ResolveMaterial(handle);
        }
        Ant::SharedPtr<TextureAsset> ResolveTexture(AssetHandle handle) const noexcept override
        {
            return manager.ResolveTexture(handle);
        }
        std::uint64_t GetMutationRevision() const noexcept override { return manager.GetMutationRevision()+previewRevision; }

        Actor& Add(const std::string& label)
        {
            auto* actor=world.ResolveActor(world.SpawnActor(label));
            if (!actor) throw std::runtime_error("Could not create asset preview object");
            return *actor;
        }

        void SetUp(EditorAssetViewer& viewer)
        {
            if (entry.m_Type==AssetType::Texture)
            {
                texture=manager.ResolveTexture(acquired);
                if (!texture || texture->GetMips().empty()) throw std::runtime_error("Texture has no readable levels");
                return;
            }
            auto& subject=Add("Preview");
            model=&subject.AddComponent<StaticMeshComponent>();
            subject.SetRootComponent(model);
            const auto ref=AssetReference::FromIdAndPath(entry.m_Data.m_Id,entry.m_Data.m_Path,entry.m_Type);
            if (entry.m_Type==AssetType::Material)
            {
                material=manager.ResolveMaterial(acquired);
                if (!material) throw std::runtime_error("Material could not be resolved");
                original=material;
                if(!entry.m_Data.m_bPackageEntry && !entry.m_Data.m_Tags.contains("AntImportPayloadSHA256"))
                {
                    const auto data=ReadAssetSourceFile(entry.m_Data.m_SourceFile);
                    if(data)
                {
                    const auto& text=data.GetValue();
                    const auto loaded=Serialization::AssetSerializer::LoadMaterial(text);
                    if(!loaded.m_Diagnostics.HasErrors())
                    {
                        graph=originalGraph=loaded.m_Document.m_EditorGraph;
                        fingerprint=Ant::IO::AtomicFileWriter::ComputeFingerprint(text).ToHexString();
                    }
                }
                }
                mesh=viewer.StudioGeometry(MaterialShape::Sphere);
                model->SetMaterialReference(ref);
                model->SetLoadedMaterialHandle(acquired);
            }
            else
            {
                mesh=manager.ResolveStaticMesh(acquired);
                if (!mesh) throw std::runtime_error("Mesh could not be resolved");
                model->SetStaticMeshReference(ref);
            }
            model->SetLoadedStaticMeshHandle(SubjectSlot);
            const auto& bounds=mesh->GetLocalBounds();
            // Normalize only the preview pose, preserving authored transforms
            // and the actual mesh dimensions in the metadata panel.
            const double scale=material ? 1. : 1./std::max(.001,bounds.SphereRadius());
            subject.SetActorTransform({-bounds.Origin()*scale,Quaternion::Identity(),{scale,scale,scale}});
            if(!viewer.m_Sweep) viewer.m_Sweep=StudioSweep();
            studio=viewer.m_Sweep;
            auto& ground=Add("Studio");
            floor=&ground.AddComponent<StaticMeshComponent>();
            ground.SetRootComponent(floor);
            floor->SetLoadedStaticMeshHandle(StudioSlot);
            floor->SetMaterialBaseColor({.038f,.047f,.062f,1});
            ground.SetActorLocation({0,0,-bounds.BoxExtent().Z()*scale-.001});
            auto& key=Add("Key light");
            light=&key.AddComponent<DirectionalLightComponent>();
            key.SetRootComponent(light);
            light->SetLightColor({1.f,.953f,.897f,1.f});
            if(!light->SetLightingSettings({.m_CastShadows=true,.m_Resolution=2048,.m_NormalBias=.006f}))
                throw std::runtime_error("Invalid preview shadow settings");
            auto& sky=Add("Ambient");
            ambient=&sky.AddComponent<SkyLightComponent>();
            sky.SetRootComponent(ambient);
            if (!ambient->SetLightingSettings({.m_SkyColor={.66f,.74f,.89f,1.f},
                    .m_GroundColor={.41f,.38f,.34f,1.f},.m_Intensity=.62f}))
                throw std::runtime_error("Invalid preview environment");
        }
    };

    EditorAssetViewer::EditorAssetViewer(EditorContext& context) : m_Context(context) {}
    EditorAssetViewer::~EditorAssetViewer()=default;
    void EditorAssetViewer::Request(std::string path)
    {
        m_CloseActive=false;
        m_Request=std::move(path);
    }
    void EditorAssetViewer::RequestLevel() {Request({});}
    void EditorAssetViewer::RequestClose() {RequestLevel();m_CloseActive=true;}

    void EditorAssetViewer::CloseTab(std::string_view path)
    {
        if(m_State && path==m_State->entry.m_AssetPathText) {RequestClose();return;}
        auto it=std::ranges::find(m_Tabs,path,&Tab::path);
        if(it!=m_Tabs.end()) m_Tabs.erase(it);
    }

    void EditorAssetViewer::MoveTab(std::string_view path,std::string_view neighbour)
    {
        const auto from=std::ranges::find(m_Tabs,path,&Tab::path);
        const auto to=std::ranges::find(m_Tabs,neighbour,&Tab::path);
        if(from==m_Tabs.end() || to==m_Tabs.end() || from==to) return;
        if(from<to) std::rotate(from,from+1,to+1);
        else std::rotate(to,from,from+1);
    }

    void EditorAssetViewer::CycleTab(Direction direction)
    {
        if(m_Tabs.empty() || IsNavigating()) return;
        const auto active=m_State?std::ranges::find(m_Tabs,m_State->entry.m_AssetPathText,&Tab::path):m_Tabs.end();
        const auto n=m_Tabs.size()+1;
        const auto i=(std::size_t(active-m_Tabs.begin())+(direction==Direction::Previous?n-1:1))%n;
        if(i==m_Tabs.size()) RequestLevel();
        else Request(m_Tabs[i].path);
    }

    Ant::Status EditorAssetViewer::RememberTab(std::string_view path)
    {
        const auto& entries=m_Context.GetAssetBrowserModel().GetEntries();
        const auto it=std::ranges::find(entries,path,&EditorAssetEntry::m_AssetPathText);
        if(it==entries.end() || (it->m_Type!=AssetType::StaticMesh &&
            it->m_Type!=AssetType::Material && it->m_Type!=AssetType::Texture))
            return Ant::Status::Failure("Not a previewable project asset: "+std::string(path));
        Remember(*it);
        return Ant::Status::Success();
    }

    EditorAssetViewer::Tab& EditorAssetViewer::Remember(const EditorAssetEntry& entry)
    {
        auto it=std::ranges::find(m_Tabs,entry.m_AssetPathText,&Tab::path);
        if(it==m_Tabs.end())
        {
            m_Tabs.emplace_back();
            it=m_Tabs.end()-1;
        }
        if(it->id!=entry.m_IdText || it->type!=entry.m_Type)
            *it=Tab{entry.m_AssetPathText,entry.m_DisplayName,entry.m_IdText,entry.m_Type};
        return *it;
    }

    void EditorAssetViewer::SnapshotTab()
    {
        if(!m_State) return;
        auto& tab=Remember(m_State->entry);
        tab.yaw=m_Yaw;tab.elevation=m_Elevation;tab.zoom=m_Zoom;
        tab.angle=m_LightAngle;tab.strength=m_KeyStrength;tab.exposure=m_Exposure;
        tab.floor=m_State->showFloor;tab.offset=m_State->offset;
        tab.clip=m_State->clip;tab.seconds=m_State->seconds;tab.rate=m_PlayRate;
        tab.graph=m_ShowGraph;tab.hasPose=true;tab.level=InLevel();
        tab.shape=m_State->shape;tab.rig=m_State->rig;tab.custom=m_State->custom;
    }
    void EditorAssetViewer::Reset()
    {
        m_Tabs.clear();
        m_LevelRequest.reset();
        CancelNavigation();
        m_State.Reset();
        m_Sweep.Reset();
        m_Shapes={};
        m_Error.clear();
        ++m_Revision;
    }

    Ant::Status EditorAssetViewer::Open(std::string_view path)
    {
        if(IsDirty()) return Ant::Status::Failure("Save or discard your material changes first");
        if (m_Context.IsPlaying() || m_Context.GetDocument().IsTransactionActive())
            return Ant::Status::Failure("Finish the active edit or play session first");
        auto& browser=m_Context.GetAssetBrowserModel();
        const auto& entries=browser.GetEntries();
        const auto it=std::ranges::find(entries,path,&EditorAssetEntry::m_AssetPathText);
        if (it==entries.end()) return Ant::Status::Failure("Unknown preview asset: "+std::string(path));
        if (it->m_Type!=AssetType::StaticMesh && it->m_Type!=AssetType::Material && it->m_Type!=AssetType::Texture)
            return Ant::Status::Failure("Use the asset viewer for a mesh, material or texture");
        auto session=Ant::MakeUnique<Session>(m_Context.GetAssetManager());
        session->entry=*it;
        const auto loaded=browser.LoadAsset(*it);
        if (!loaded.m_bSuccess) return Ant::Status::Failure(loaded.m_ErrorMessage);
        session->acquired=loaded.m_Handle;
        try {session->SetUp(*this);}
        catch (const std::exception& error) {return Ant::Status::Failure(error.what());}
        const bool switching=Active() && m_State->entry.m_AssetPathText!=it->m_AssetPathText;
        if(switching) SnapshotTab();
        const auto& tab=Remember(*it);
        const bool restore=tab.hasPose && (!Active() || switching);
        m_State=std::move(session);
        m_LevelRequest.reset();
        m_Error.clear();
        CancelNavigation();
        ++m_Revision;
        m_ShowGraph=!GraphSource().empty();
        m_Turntable=m_Animate=false;
        m_Exposure=0; m_PlayRate=1;
        Reframe();
        SetKeyLight(10,4.8f);
        if(restore)
        {
            m_Yaw=tab.yaw;m_Elevation=tab.elevation;m_Zoom=tab.zoom;m_Exposure=tab.exposure;
            m_PlayRate=tab.rate;
            m_State->offset=tab.offset;
            ShowFloor(tab.floor);
            if(Material() && tab.shape!=MaterialShape::Sphere)
            {
                AssetHandle model;
                if(tab.custom.IsValid())
                {
                    const auto& assets=m_Context.GetAssetManager();
                    model=assets.FindLoadedHandle(tab.custom.GetAssetPath());
                    if(!model.IsValid() || assets.GetAssetReference(model)!=tab.custom) model={};
                }
                if(auto status=UseShape(tab.shape,model);!status) m_Error=status.GetError();
            }
            if(Mesh() && tab.rig!=StudioLight::Neutral)
                if(auto status=SetLightPreset(tab.rig);!status) m_Error=status.GetError();
            SetKeyLight(tab.angle,tab.strength);
            if(GraphEditable()) m_ShowGraph=tab.graph;
            if(tab.level && Material()) (void)SetLevelPreview(true);
            if(tab.clip!=BindPoseClip && Mesh() && Mesh()->GetSkeleton() &&
               tab.clip<Mesh()->GetSkeleton()->m_Clips.size())
                if(auto sample=Sample(tab.clip,tab.seconds);!sample) m_Error=sample.GetError();
            UpdateCamera(1024,768);
        }
        return Ant::Status::Success();
    }

    Ant::Status EditorAssetViewer::Advance(double seconds)
    {
        if (HasSavePrompt()) return Ant::Status::Success();
        if (m_Request)
        {
            const auto request=std::exchange(m_Request,std::nullopt);
            if (request->empty())
            {
                if(m_State && m_CloseActive)
                {
                    auto it=std::ranges::find(m_Tabs,m_State->entry.m_AssetPathText,&Tab::path);
                    if(it!=m_Tabs.end()) m_Tabs.erase(it);
                }
                else SnapshotTab();
                m_State.Reset();
                m_LevelRequest.reset();
                m_CloseActive=false;
                ++m_Revision;
                m_Error.clear();
            }
            else if(auto result=Open(*request);!result) return result;
        }
        if(m_LevelRequest)
        {
            const bool target=*std::exchange(m_LevelRequest,std::nullopt);
            if(auto changed=SetLevelPreview(target);!changed) return changed;
        }
        if (!m_State || !std::isfinite(seconds)) return Ant::Status::Success();
        const double delta=std::clamp(seconds,0.,.1);
        if(m_Turntable) m_Yaw=std::remainder(m_Yaw+float(delta*24),360.f);
        if(m_Animate && m_State->clip!=BindPoseClip && m_State->mesh)
        {
            const double length=m_State->mesh->GetSkeleton()->m_Clips[m_State->clip].m_Duration;
            if (length>0)
                return Sample(m_State->clip,std::fmod(m_State->seconds+m_PlayRate*delta,length));
        }
        return Ant::Status::Success();
    }

    const Ant::Scene::World& EditorAssetViewer::World() const noexcept {return m_State->world;}
    const IRenderAssetResolver* EditorAssetViewer::OverrideResolver() const noexcept
    {
        return m_State && m_State->mesh && !InLevel() ? m_State.Get() : nullptr;
    }
    const Ant::Render::RenderCamera& EditorAssetViewer::Camera() const noexcept {return m_State->camera;}
    const EditorAssetEntry& EditorAssetViewer::Entry() const noexcept {return m_State->entry;}
    const StaticMeshAsset* EditorAssetViewer::Mesh() const noexcept {return m_State?m_State->mesh.Get():nullptr;}
    const TextureAsset* EditorAssetViewer::Texture() const noexcept {return m_State?m_State->texture.Get():nullptr;}
    const MaterialAsset* EditorAssetViewer::Material() const noexcept {return m_State?m_State->material.Get():nullptr;}
    double EditorAssetViewer::Radius() const noexcept {return m_State?m_State->radius:0;}
    std::size_t EditorAssetViewer::Clip() const noexcept {return m_State?m_State->clip:BindPoseClip;}
    double EditorAssetViewer::Time() const noexcept {return m_State?m_State->seconds:0;}

    namespace
    {
        EditorMaterialAppearance Properties(const MaterialAsset& asset)
        {
            const auto& color=asset.GetBaseColor();
            const auto& surface=asset.GetSurfaceParameters();
            const auto& glow=surface.m_Emissive;
            EditorMaterialAppearance result{{color.R(),color.G(),color.B(),color.A()},surface.m_Metallic,
                surface.m_Roughness,surface.m_NormalScale,{glow.R(),glow.G(),glow.B()},
                surface.m_SpecularFactor,surface.m_ClearcoatFactor,surface.m_ClearcoatRoughness,{}};
            for(const auto slot:MaterialTextureSlots)
                result.textures[std::size_t(slot)]=asset.GetTextureReference(slot);
            return result;
        }

        Ant::SharedPtr<MaterialAsset> Parent(EditorContext& context,const MaterialAsset& source)
        {
            const auto& ref=source.GetParent();
            if(!ref.IsValid()) return {};
            const auto* entry=ref.IsPersistent()?context.GetAssetRegistry().FindById(ref.GetId()):
                                               context.GetAssetRegistry().FindByPath(ref.GetAssetPath());
            if(!entry || entry->m_Type!=AssetType::Material) return {};
            auto& manager=context.GetAssetManager();
            return manager.ResolveMaterial(manager.FindLoadedHandle(entry->m_Path));
        }

        constexpr MaterialOverride TextureFields[]={
            MaterialOverride::AlbedoTexture,MaterialOverride::NormalTexture,MaterialOverride::OrmTexture};
    }

    bool EditorAssetViewer::Editable() const noexcept
    {
        return m_State && m_State->material && !m_State->fingerprint.empty();
    }

    bool EditorAssetViewer::IsDirty() const noexcept
    {
        return Editable() && (m_State->original!=m_State->material || m_State->graph!=m_State->originalGraph);
    }

    EditorMaterialAppearance EditorAssetViewer::Appearance() const
    {
        if(!Material()) return {};
        auto result=Properties(*Material());
        result.inherit=m_State->inherit;
        return result;
    }

    void EditorAssetViewer::RevertMaterial()
    {
        if(!IsDirty()) return;
        m_State->compareSaved=false;
        m_State->material=m_State->original;
        m_State->graph=m_State->originalGraph;
        m_State->leases={};
        m_State->inherit=MaterialOverride::None;
        ++m_State->previewRevision;
        m_Error.clear();
    }

    Ant::Status EditorAssetViewer::InheritAppearance()
    {
        if(!Editable()) return Ant::Status::Failure("This material is read-only");
        const auto parent=Parent(m_Context,*m_State->original);
        if(!parent) return Ant::Status::Failure("The parent material is not available");
        auto values=Properties(*parent);
        values.inherit=m_State->original->GetOverrides();
        return PreviewMaterial(values);
    }

    namespace
    {
        Serialization::MaterialAssetDocument SourceDocument(const MaterialAsset& source)
        {
            Serialization::MaterialAssetDocument doc;
            doc.m_BaseColor=source.GetBaseColor();
            doc.m_Surface=source.GetSurfaceParameters();
            doc.m_AlbedoTexture=source.GetTextureReference(MaterialTextureSlots[0]);
            doc.m_NormalTexture=source.GetTextureReference(MaterialTextureSlots[1]);
            doc.m_OrmTexture=source.GetTextureReference(MaterialTextureSlots[2]);
            return doc;
        }
    }

    bool EditorAssetViewer::GraphEditable() const noexcept
    {
        return Editable() && !Material()->GetParent().IsValid();
    }

    std::string_view EditorAssetViewer::GraphSource() const noexcept
    {
        return GraphEditable()?std::string_view(m_State->graph):std::string_view{};
    }

    Serialization::MaterialGraph EditorAssetViewer::ReadGraph() const
    {
        if(!GraphEditable()) return {};
        if(!m_State->graph.empty()) return Serialization::MaterialGraph::Parse(m_State->graph);
        return Serialization::MaterialGraph::FromMaterial(SourceDocument(*Material()));
    }

    Ant::Status EditorAssetViewer::PreviewGraph(const Serialization::MaterialGraph& graph)
    {
        if(!GraphEditable()) return Ant::Status::Failure("Open an editable base material");
        auto doc=SourceDocument(*m_State->original);
        if(auto status=graph.Evaluate(doc); !status) return status;
        std::string encoded;
        try {encoded=graph.Serialize();}
        catch(const std::exception& error) {return Ant::Status::Failure(error.what());}
        const MaterialAsset surface(doc.m_BaseColor,doc.m_AlbedoTexture,AssetHandle{},m_State->original->GetDebugName(),
            doc.m_Surface,doc.m_NormalTexture,doc.m_OrmTexture);
        if(auto status=PreviewSurface(Properties(surface)); !status) return status;
        m_State->graph=std::move(encoded);
        m_Error.clear();
        return Ant::Status::Success();
    }

    Ant::Status EditorAssetViewer::FlattenGraph()
    {
        if(GraphSource().empty()) return Ant::Status::Failure("No graph to convert");
        m_State->graph.clear();
        return Ant::Status::Success();
    }

    Ant::Status EditorAssetViewer::PreviewMaterial(const EditorMaterialAppearance& input)
    {
        if(!GraphSource().empty()) return Ant::Status::Failure("Edit these parameters in the material graph");
        return PreviewSurface(input);
    }

    Ant::Status EditorAssetViewer::PreviewSurface(const EditorMaterialAppearance& input)
    {
        if(!Editable()) return Ant::Status::Failure("This source material is read-only");
        const auto& source=*m_State->original;
        const auto before=Properties(source);
        auto values=input;
        if(!std::ranges::all_of(values.color,[](float f){return f>=0 && f<=1;}) ||
           !std::ranges::all_of(values.emissive,[](float f){return std::isfinite(f) && f>=0;}) ||
           !(values.metallic>=0 && values.metallic<=1 && values.roughness>=0 && values.roughness<=1 &&
             values.normalScale>=0 && (values.normalScale<=4 || values.normalScale==before.normalScale) &&
             values.specular>=0 && values.specular<=1 && values.coat>=0 && values.coat<=1 &&
             values.coatRoughness>=0 && values.coatRoughness<=1))
            return Ant::Status::Failure("Material parameters are outside their allowed ranges");

        auto mask=source.GetOverrides();
        values.inherit=MaterialOverride::None;
        if(source.GetParent().IsValid())
        {
            const auto parent=Parent(m_Context,source);
            if(!parent) return Ant::Status::Failure("The parent material is unavailable");
            const auto base=Properties(*parent);
            // Preserve explicit, unchanged overrides. Only a requested reset can restore inheritance.
            const auto field=[&](MaterialOverride key,const auto& value,const auto& saved,const auto& inherited)
            {
                const bool reset=HasMaterialOverride(input.inherit,key) && HasMaterialOverride(mask,key) && value==inherited;
                if(reset) values.inherit=SetMaterialOverrideFlag(values.inherit,key,true);
                if(reset || value!=saved) mask=SetMaterialOverrideFlag(mask,key,!reset);
            };
            field(MaterialOverride::BaseColor,values.color,before.color,base.color);
            field(MaterialOverride::Metallic,values.metallic,before.metallic,base.metallic);
            field(MaterialOverride::Roughness,values.roughness,before.roughness,base.roughness);
            field(MaterialOverride::NormalScale,values.normalScale,before.normalScale,base.normalScale);
            field(MaterialOverride::Emissive,values.emissive,before.emissive,base.emissive);
            field(MaterialOverride::SpecularFactor,values.specular,before.specular,base.specular);
            field(MaterialOverride::ClearcoatFactor,values.coat,before.coat,base.coat);
            field(MaterialOverride::ClearcoatRoughness,values.coatRoughness,before.coatRoughness,base.coatRoughness);
            for(std::size_t i=0;i<3;++i) field(TextureFields[i],values.textures[i],before.textures[i],base.textures[i]);
        }
        if(values==before)
        {
            m_State->compareSaved=false;
            m_State->material=m_State->original;
            m_State->leases={};
            m_State->inherit=MaterialOverride::None;
            ++m_State->previewRevision;
            m_Error.clear();
            return Ant::Status::Success();
        }
        if(values==Appearance()) return Ant::Status::Success();
        auto surface=source.GetSurfaceParameters();
        surface.m_Metallic=values.metallic;
        surface.m_Roughness=values.roughness;
        surface.m_NormalScale=values.normalScale;
        surface.m_SpecularFactor=values.specular;
        surface.m_ClearcoatFactor=values.coat;
        surface.m_ClearcoatRoughness=values.coatRoughness;
        const auto& glow=values.emissive;
        surface.m_Emissive=LinearColor(glow[0],glow[1],glow[2],surface.m_Emissive.A());
        const auto& c=values.color;
        auto preview=Ant::MakeShared<MaterialAsset>(LinearColor(c[0],c[1],c[2],c[3]),values.textures[0],
            AssetHandle{},source.GetDebugName(),surface,values.textures[1],values.textures[2],source.GetParent(),mask);
        decltype(m_State->leases) next{};
        for(const auto slot:MaterialTextureSlots)
        {
            const auto index=std::size_t(slot);
            const auto& ref=values.textures[index];
            if(ref==source.GetTextureReference(slot))
                preview->SetLoadedTextureHandle(slot,source.GetLoadedTextureHandle(slot));
            else if(ref.IsValid())
            {
                auto& lease=next[index];
                if(ref==Material()->GetTextureReference(slot) && m_State->leases[index])
                    lease=m_State->leases[index];
                else
                {
                    const auto& registry=m_Context.GetAssetRegistry();
                    const auto* item=ref.IsPersistent()?registry.FindById(ref.GetId()):registry.FindByPath(ref.GetAssetPath());
                    if(!item || item->m_Type!=AssetType::Texture || ref.GetAssetPath()!=item->m_Path ||
                       (ref.GetTypeHint()!=AssetType::Unknown && ref.GetTypeHint()!=AssetType::Texture))
                        return Ant::Status::Failure("The selected texture is missing or has an incompatible type");
                    lease=Ant::MakeShared<Session::Lease>(m_State->manager);
                    const auto acquired=m_State->manager.Load(ref);
                    if(!acquired.IsValid()) return Ant::Status::Failure(acquired.GetErrorMessage());
                    lease->handle=acquired.m_Handle;
                    if(!m_State->manager.ResolveTexture(lease->handle))
                        return Ant::Status::Failure("Could not load the selected texture");
                }
                preview->SetLoadedTextureHandle(slot,lease->handle);
            }
            else if(ref!=AssetReference{}) return Ant::Status::Failure("Invalid texture reference");
        }
        m_State->material=std::move(preview);
        m_State->leases=std::move(next);
        m_State->inherit=values.inherit;
        ++m_State->previewRevision;
        m_Error.clear();
        return Ant::Status::Success();
    }

    Ant::Status EditorAssetViewer::SaveMaterial()
    {
        if (!IsDirty()) return Ant::Status::Failure("No pending material changes");
        const auto before=Properties(*m_State->original);
        const auto current=Appearance();
        const auto& item=m_State->entry;
        const auto ref=AssetReference::FromIdAndPath(item.m_Data.m_Id,item.m_Data.m_Path,item.m_Type);
        const auto saved=m_Context.CommitMaterialEdit(ref,m_State->fingerprint,[&](auto& document){
            document.m_EditorGraph=m_State->graph;
            // The effective mask records deliberate resets and new overrides. Untouched fields retain
            // the original authored data, including any surface options this editor does not expose.
            if(document.m_Parent.IsValid()) document.m_Overrides=Material()->GetOverrides();
            if(current.color!=before.color)
            {
                const auto& c=current.color;
                document.m_BaseColor=LinearColor(c[0],c[1],c[2],c[3]);
            }
            if(current.metallic!=before.metallic) document.m_Surface.m_Metallic=current.metallic;
            if(current.roughness!=before.roughness) document.m_Surface.m_Roughness=current.roughness;
            if(current.normalScale!=before.normalScale) document.m_Surface.m_NormalScale=current.normalScale;
            if(current.emissive!=before.emissive)
            {
                const auto& glow=current.emissive;
                document.m_Surface.m_Emissive=LinearColor(glow[0],glow[1],glow[2],document.m_Surface.m_Emissive.A());
            }
            if(current.specular!=before.specular) document.m_Surface.m_SpecularFactor=current.specular;
            if(current.coat!=before.coat) document.m_Surface.m_ClearcoatFactor=current.coat;
            if(current.coatRoughness!=before.coatRoughness) document.m_Surface.m_ClearcoatRoughness=current.coatRoughness;
            if(current.textures[0]!=before.textures[0]) document.m_AlbedoTexture=current.textures[0];
            if(current.textures[1]!=before.textures[1]) document.m_NormalTexture=current.textures[1];
            if(current.textures[2]!=before.textures[2]) document.m_OrmTexture=current.textures[2];
            return Ant::Status::Success();
        });
        if(!saved) return Ant::Status::Failure(saved.GetError());
        m_State->fingerprint=saved.GetValue();
        m_State->originalGraph=m_State->graph;
        m_State->compareSaved=false;
        m_State->material=m_State->original=m_State->manager.ResolveMaterial(m_State->acquired);
        m_State->leases={};
        m_State->inherit=MaterialOverride::None;
        ++m_State->previewRevision;
        m_Error.clear();
        return Ant::Status::Success();
    }

    Ant::Status EditorAssetViewer::Sample(std::size_t clip,double seconds)
    {
        const auto* skeleton=Mesh()?Mesh()->GetSkeleton():nullptr;
        if(!skeleton || !std::isfinite(seconds) || (clip!=BindPoseClip && clip>=skeleton->m_Clips.size()))
            return Ant::Status::Failure("Invalid animation or time");
        if(clip==BindPoseClip)
        {
            m_State->model->ClearSkinPose();
            m_State->seconds=0; m_Animate=false;
        }
        else
        {
            seconds=std::clamp(seconds,0.,skeleton->m_Clips[clip].m_Duration);
            auto pose=Mesh()->EvaluateSkinPose(clip,seconds,clip,seconds,0);
            if(!pose) return Ant::Status::Failure("Animation could not be sampled");
            m_State->model->SetSkinPose(std::move(*pose));
            m_State->seconds=seconds;
        }
        m_State->clip=clip;
        return Ant::Status::Success();
    }

    EditorAssetViewer::LevelMaterial EditorAssetViewer::LevelOverride() const noexcept
    {
        if(!InLevel() || m_State->compareSaved || m_State->material==m_State->original) return {};
        return {m_State->acquired,m_State->material};
    }

    bool EditorAssetViewer::InLevel() const noexcept
    {
        return m_State && m_State->inLevel;
    }

    void EditorAssetViewer::CompareSaved(bool enabled) noexcept
    {
        if(!Material()) return;
        enabled=enabled && IsDirty();
        if(enabled!=m_State->compareSaved)
        {
            m_State->compareSaved=enabled;
            ++m_State->previewRevision;
        }
    }

    bool EditorAssetViewer::ComparingSaved() const noexcept
    {
        return m_State && m_State->compareSaved && IsDirty();
    }

    void EditorAssetViewer::RequestLevelPreview(bool enabled)
    {
        if(Material()) m_LevelRequest=enabled;
    }

    Status EditorAssetViewer::SetLevelPreview(bool enabled)
    {
        if(!Material()) return Status::Failure("Open a material to inspect it in the level");
        if(InLevel()==enabled) return Status::Success();
        if(enabled && (m_Context.IsPlaying() || m_Context.GetDocument().IsTransactionActive()))
            return Status::Failure("Finish the active level edit first");
        m_State->users.clear();
        m_State->inLevel=enabled;
        m_Turntable=false;
        CompareSaved(false);
        if(enabled)
        {
            // Track actual loaded bindings, including section defaults. Do not
            // count dormant overrides, hidden actors or same-name lookalikes.
            const auto hidden=m_Context.HiddenActors();
            const auto& manager=m_State->manager;
            m_Context.GetWorld().ForEachActor([&](const Actor& actor) {
                if(actor.IsPendingKill() || std::ranges::find(hidden,actor.GetHandle())!=hidden.end()) return;
                bool bound=false;
                actor.ForEachComponent([&](const ActorComponent& component) {
                    const auto* part=dynamic_cast<const StaticMeshComponent*>(&component);
                    if(bound || !part || !part->IsActive()) return;
                    const auto handle=part->GetLoadedStaticMeshHandle();
                    if(!handle.IsValid()) return;
                    if(part->GetLoadedMaterialHandle().IsValid() || part->GetMaterialReference().IsValid())
                    {
                        bound=part->GetLoadedMaterialHandle()==m_State->acquired;
                        return;
                    }
                    const auto geometry=manager.ResolveStaticMesh(handle);
                    if(!geometry) return;
                    for(std::size_t i=0;i<geometry->GetSections().size() && !bound;++i)
                        if(manager.ResolveMeshSectionMaterial(handle,i)==m_State->acquired) bound=true;
                });
                if(bound) m_State->users.push_back({actor.GetHandle(),actor.GetDebugLabel()});
            });
            std::ranges::stable_sort(m_State->users,{},&Session::User::label);
            Reframe();
        }
        UpdateCamera(std::max(1.f,m_State->camera.m_ViewportWidth),std::max(1.f,m_State->camera.m_ViewportHeight));
        return Status::Success();
    }

    std::size_t EditorAssetViewer::UserCount() const noexcept {return InLevel()?m_State->users.size():0;}
    std::string_view EditorAssetViewer::UserLabel(std::size_t index) const noexcept
    {
        if(index>=UserCount()) return {};
        return m_State->users[index].label;
    }

    std::optional<std::size_t> EditorAssetViewer::FocusedUser() const noexcept
    {
        return InLevel()?m_State->levelView.user:std::nullopt;
    }

    bool EditorAssetViewer::FrameUser(std::size_t index)
    {
        if(index>=UserCount()) return false;
        const auto& user=m_State->users[index];
        if(!m_Context.GetWorld().ResolveActor(user.actor)) return false;
        const auto bounds=ActorBounds(m_Context,user.actor);
        if(!bounds.valid) return false;
        auto& view=m_State->levelView;
        const auto& camera=m_State->camera;
        const double aspect=std::min(1.,double(camera.m_ViewportWidth)/std::max(1.f,camera.m_ViewportHeight));
        const double half=std::atan(std::tan(view.fov*std::numbers::pi/360.)*aspect);
        view.pivot=bounds.centre;
        view.distance=std::max(.25,1.12*bounds.extent.Length()/std::max(.05,std::sin(half)));
        view.user=index;
        UpdateCamera(camera.m_ViewportWidth,camera.m_ViewportHeight);
        return true;
    }

    void EditorAssetViewer::OrbitLevel(float dx,float dy,float wheel)
    {
        if(!InLevel() || !std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(wheel)) return;
        auto& view=m_State->levelView;
        const auto right=view.rotation.RotateVector(Vector3::UnitX());
        const auto yaw=Quaternion::FromAxisAngleDegrees(Vector3::UnitZ(),-double(dx)*.32);
        const auto pitch=Quaternion::FromAxisAngleDegrees(right,double(dy)*.27);
        const auto rotated=(view.rotation*pitch*yaw).Normalized();
        if(std::abs(rotated.RotateVector(Vector3::UnitZ()).Z())<.9999)
            view.rotation=rotated;
        if(wheel!=0) view.distance=std::clamp(view.distance*std::exp(-double(wheel)*.14),.08,100000.);
    }

    void EditorAssetViewer::Reframe()
    {
        if(InLevel())
        {
            auto& view=m_State->levelView;
            view={};
            Transform pose({-6,0,4},Quaternion::FromAxisAngleDegrees(Vector3::UnitX(),30.)*Quaternion(.5,.5,.5,.5),
                {1,1,1});
            if(const auto& last=m_Context.SceneView().m_LastView;last && last->m_Projection==0)
            {
                pose=last->m_Pose;
                view.distance=std::max(.08,last->m_OrbitDistance);
                view.fov=last->m_Fov;
                view.nearPlane=last->m_Near;
                view.farPlane=last->m_Far;
            }
            else
            {
                bool found=false;
                m_Context.GetWorld().ForEachActor([&](const Actor& actor){
                    if(found || actor.IsPendingKill()) return;
                    const auto* camera=actor.GetComponent<CameraComponent>();
                    if(!camera || !camera->IsActive()) return;
                    pose=camera->GetWorldTransform();
                    view.fov=camera->GetFieldOfViewYDegrees();
                    view.nearPlane=camera->GetNearClipPlane();
                    view.farPlane=camera->GetFarClipPlane();
                    found=true;
                });
            }
            view.rotation=pose.GetRotation();
            view.pivot=pose.GetLocation()+view.rotation.RotateVector(Vector3::UnitZ())*view.distance;
            return;
        }
        m_Yaw=145; m_Elevation=13; m_Zoom=1;
        if (m_State)
        {
            m_State->offset={};
            UpdateCamera(1024,768);
        }
    }

    void EditorAssetViewer::ShowFloor(bool enabled)
    {
        if(m_State && m_State->floor) m_State->showFloor=enabled;
    }
    bool EditorAssetViewer::HasFloor() const noexcept
    {
        return m_State && m_State->floor && m_State->showFloor;
    }

    MaterialShape EditorAssetViewer::Shape() const noexcept
    {
        return m_State?m_State->shape:MaterialShape::Sphere;
    }

    StudioLight EditorAssetViewer::LightPreset() const noexcept
    {
        return m_State?m_State->rig:StudioLight::Neutral;
    }

    AssetHandle EditorAssetViewer::SelectedMesh() const noexcept
    {
        const auto primary=m_Context.GetDocument().GetSelectedActorId();
        const auto* actor=m_Context.GetWorld().GetSceneObjectRegistry().ResolveActor(primary).m_Actor;
        const auto* component=actor?actor->GetComponent<StaticMeshComponent>():nullptr;
        return component?component->GetLoadedStaticMeshHandle():AssetHandle{};
    }

    bool EditorAssetViewer::CanPreviewSelection() const noexcept
    {
        return Material() && m_Context.GetAssetManager().ResolveStaticMesh(SelectedMesh())!=nullptr;
    }

    Status EditorAssetViewer::SetShape(MaterialShape shape)
    {
        return UseShape(shape,shape==MaterialShape::Selected?SelectedMesh():AssetHandle{});
    }

    Ant::SharedPtr<StaticMeshAsset> EditorAssetViewer::StudioGeometry(MaterialShape shape)
    {
        const auto index=static_cast<std::size_t>(shape);
        if(index>=m_Shapes.size()) return {};
        auto& geometry=m_Shapes[index];
        if(!geometry)
        {
            switch(shape)
            {
            case MaterialShape::Sphere:geometry=MaterialSphere();break;
            case MaterialShape::Box:geometry=Studio::BeveledBox();break;
            case MaterialShape::Cylinder:geometry=Studio::Cylinder();break;
            case MaterialShape::Plane:geometry=Studio::Plane();break;
            default:return {};
            }
        }
        return geometry;
    }

    Status EditorAssetViewer::UseShape(MaterialShape shape,AssetHandle selected)
    {
        if(!m_State || !Material() || InLevel())
            return Status::Failure("Open a material in the studio");
        try
        {
            auto& view=*m_State;
            if(shape==view.shape && shape!=MaterialShape::Selected) return Status::Success();
            Ant::SharedPtr<StaticMeshAsset> geometry;
            AssetReference reference;
            if(shape==MaterialShape::Selected)
            {
                geometry=view.manager.ResolveStaticMesh(selected);
                if(!geometry) return Status::Failure("Select a mesh actor in the level first");
                reference=view.manager.GetAssetReference(selected);
            }
            else
            {
                geometry=StudioGeometry(shape);
                if(!geometry) return Status::Failure("Invalid studio mesh");
            }

            const auto bounds=geometry->GetLocalBounds();
            const double scale=shape==MaterialShape::Selected?1./std::max(.001,bounds.SphereRadius()):1.;
            // Only the preview world's private slot changes. No assignment or
            // typed acquisition reaches the source component or scene ledger.
            view.model->ClearSkinPose();
            view.mesh=std::move(geometry);
            view.shape=shape;
            view.custom=std::move(reference);
            view.clip=BindPoseClip;
            view.seconds=0;
            m_Animate=false;
            view.model->GetOwner()->SetActorTransform({-bounds.Origin()*scale,Quaternion::Identity(),{scale,scale,scale}});
            view.floor->GetOwner()->SetActorLocation({0,0,-bounds.BoxExtent().Z()*scale-.001});
            ++view.previewRevision;
            return Status::Success();
        }
        catch(const std::exception& error) {return Status::Failure(error.what());}
    }

    Status EditorAssetViewer::SetLightPreset(StudioLight selected)
    {
        if(!m_State || !m_State->light || !m_State->ambient || InLevel())
            return Status::Failure("Open a mesh or material in the studio");
        struct Setup
        {
            LinearColor key,sky,ground,floor;
            float fill,angle,power;
            double height;
        };
        static const Setup settings[]={
            {{1.f,.953f,.897f,1},{.66f,.74f,.89f,1},{.41f,.38f,.34f,1},{.038f,.047f,.062f,1},.62f,10.f,4.8f,1.12},
            {{1.f,.98f,.957f,1},{.92f,.96f,1.f,1},{.72f,.70f,.68f,1},{.12f,.13f,.15f,1},1.34f,54.f,2.65f,1.5},
            {{1.f,.62f,.31f,1},{.79f,.53f,.46f,1},{.51f,.34f,.28f,1},{.062f,.036f,.025f,1},.69f,85.f,6.3f,.58},
            {{.59f,.82f,1.f,1},{.42f,.66f,.92f,1},{.18f,.28f,.45f,1},{.026f,.039f,.063f,1},.7f,-39.f,6.9f,.83}
        };
        if(static_cast<std::size_t>(selected)>=std::size(settings)) return Status::Failure("Invalid studio lighting");
        const auto& rig=settings[static_cast<std::size_t>(selected)];
        if(!m_State->ambient->SetLightingSettings({.m_SkyColor=rig.sky,.m_GroundColor=rig.ground,.m_Intensity=rig.fill}))
            return Status::Failure("Invalid ambient lighting");
        m_State->light->SetLightColor(rig.key);
        m_State->floor->SetMaterialBaseColor(rig.floor);
        m_State->rig=selected;
        m_State->keyHeight=rig.height;
        SetKeyLight(rig.angle,rig.power);
        return Status::Success();
    }

    void EditorAssetViewer::SetKeyLight(float angle,float intensity)
    {
        m_LightAngle=angle; m_KeyStrength=intensity;
        if(!m_State || !m_State->light) return;
        const auto direction=Quaternion::FromAxisAngleDegrees(Vector3::UpVector(),angle)
            .RotateVector(Vector3(1,0,m_State->keyHeight).Normalized());
        m_State->light->SetIntensity(intensity);
        m_State->light->SetRelativeTransform({{0,0,4},Quaternion::FindBetween(Vector3::ForwardVector(),direction),{1,1,1}});
    }

    void EditorAssetViewer::Pan(float x,float y)
    {
        if(!m_State) return;
        const auto& view=m_State->camera;
        const auto delta=view.m_WorldTransform.GetRotation().RotateVector(Vector3(-x,y,0));
        if(InLevel())
        {
            auto& lens=m_State->levelView;
            const auto span=2*lens.distance*std::tan(lens.fov*std::numbers::pi/360.);
            lens.pivot=lens.pivot+delta*(span/std::max(1.f,view.m_ViewportHeight));
            return;
        }
        m_State->offset=m_State->offset+delta*(2.5*m_State->radius*m_Zoom/std::max(1.f,view.m_ViewportHeight));
    }

    void EditorAssetViewer::UpdateCamera(float width,float height)
    {
        if(!m_State || width<=0 || height<=0) return;
        auto& c=m_State->camera;
        if(InLevel())
        {
            const auto& lens=m_State->levelView;
            const auto eye=lens.pivot-lens.rotation.RotateVector(Vector3::UnitZ())*lens.distance;
            c.m_PreviousViewProjectionMatrix=c.m_ViewProjectionMatrix;
            c.m_WorldTransform=Transform(eye,lens.rotation,{1,1,1});
            c.m_ViewMatrix=c.m_WorldTransform.ToInverseMatrixWithScale();
            c.m_ProjectionMatrix=Matrix4x4::PerspectiveFovLH(lens.fov,double(width)/height,lens.nearPlane,lens.farPlane);
            c.m_ViewProjectionMatrix=c.m_ViewMatrix*c.m_ProjectionMatrix;
            c.m_ViewportWidth=width; c.m_ViewportHeight=height;
            return;
        }
        const auto orientation=Quaternion::FromAxisAngleDegrees(Vector3::UnitX(),m_Elevation)*
            Quaternion(.5,.5,.5,.5)*Quaternion::FromAxisAngleDegrees(Vector3::UnitZ(),m_Yaw);
        const auto radius=m_State->radius;
        const double aspect=double(width)/height;
        const double distance=radius*3.74*m_Zoom/std::min(aspect,1.);
        const auto eye=m_State->center+m_State->offset-orientation.RotateVector(Vector3::UnitZ())*distance;
        if(m_State->floor)
        {
            const bool visible=m_State->showFloor && eye.Z()>m_State->floor->GetWorldLocation().Z()+radius*.02 &&
                std::hypot(eye.X(),eye.Y())<5.55;
            if(m_State->floor->IsActive()!=visible) m_State->floor->SetActive(visible);
        }
        c.m_PreviousViewProjectionMatrix=c.m_ViewProjectionMatrix;
        c.m_WorldTransform=Transform(eye,orientation,{1,1,1});
        c.m_ViewMatrix=c.m_WorldTransform.ToInverseMatrixWithScale();
        c.m_ProjectionMatrix=Matrix4x4::PerspectiveFovLH(38.,aspect,radius*.008,distance+radius*20);
        c.m_ViewProjectionMatrix=c.m_ViewMatrix*c.m_ProjectionMatrix;
        c.m_ViewportWidth=width; c.m_ViewportHeight=height;
    }
}
