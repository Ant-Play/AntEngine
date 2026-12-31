#include "EditorSceneDocumentImpl.h"
#include "EditorSceneImports.h"
#include "EditorLightMixer.h"
#include "LegacyGameplayMigration.h"

#include "Actor.h"
#include "AssetMetadata.h"
#include "ProjectPaths.h"
#include "SceneAssetServices.h"
#include "SceneComponent.h"
#include "SceneReflection.h"
#include "StaticMeshComponent.h"
#include "StaticMeshAsset.h"
#include "GameplayQueries.h"
#include <cmath>

#include <algorithm>
#include <fstream>
#include <utility>
#include <unordered_set>

namespace Ant::Editor
{
    using namespace Ant::Serialization;
    using Ant::IO::AtomicFileWriter;
    using Ant::Scene::SceneObjectId;
    namespace fs = std::filesystem;

    namespace
    {
        using TextResult = Ant::Result<std::string, std::string>;
        TextResult ReadSceneText(const fs::path& path)
        {
            std::ifstream in(path, std::ios::binary | std::ios::ate);
            if (!in)
                return TextResult::Failure("could not open scene file: " + path.string());
            const std::streamoff size = in.tellg();
            std::string text;
            if (size < 0 || static_cast<std::uintmax_t>(size) > text.max_size())
                return TextResult::Failure(
                    "scene length is unavailable or cannot be represented: " + path.string());
            text.resize(static_cast<std::size_t>(size));
            in.seekg(0);
            if (!in.read(text.data(), size) || in.peek() != std::char_traits<char>::eof() ||
                in.bad())
                return TextResult::Failure("scene file changed or could not be read completely: " +
                                           path.string());
            return TextResult::Success(std::move(text));
        }

        Ant::IO::AtomicFilePrepareResult PrepareWrite(const fs::path& target,
                                                      std::string_view bytes, bool install)
        {
            Ant::IO::AtomicFileRequest request;
            request.m_TargetPath = target;
            request.m_Content = bytes;
            request.m_Operation = install ? Ant::IO::AtomicFileOperation::InstallIfAbsent
                                          : Ant::IO::AtomicFileOperation::ReplaceExisting;
            request.m_Validator = [bytes](std::string_view readback) {
                return bytes == readback
                           ? Ant::Status::Success()
                           : Ant::Status::Failure(
                                 "scene readback differs from the validated document");
            };
            return AtomicFileWriter::Prepare(request);
        }
    } // namespace

    EditorSceneDocument::EditorSceneDocument(EditorContext& context)
        : m_Impl(Ant::MakeUnique<Impl>(context))
    {
    }
    EditorSceneDocument::~EditorSceneDocument() = default;
    bool EditorSceneDocument::IsOpen() const noexcept
    {
        return !m_Impl->m_SceneId.IsZero();
    }

    Ant::Result<Ant::UniquePtr<Ant::Scene::World>, std::string> EditorSceneDocument::CreatePlayWorld()
    {
        using Result = Ant::Result<Ant::UniquePtr<Ant::Scene::World>, std::string>;
        if (IsTransactionActive())
            return Result::Failure("finish the active document transaction before Play");
        const auto synced = m_Impl->SyncExternalChanges();
        if (!synced)
            return Result::Failure(synced.GetError());
        auto authored = ValidateSceneDocument(Impl::Document(*m_Impl->Snapshot()), m_Impl->Services());
        if (!authored)
            return Result::Failure(DescribeSceneFailure(authored.GetError()));
        auto world = Ant::MakeUnique<Ant::Scene::World>();
        world->SetTypeRegistry(m_Impl->Services().m_TypeRegistry);
        if (!world->SetActorTypeCatalog(m_Impl->Services().m_ActorTypeCatalog))
            return Result::Failure("could not configure the Play world");
        auto staged = PrepareSceneInWorld(std::move(authored.GetValue()), m_Impl->Services(),
            m_Impl->m_Ledger.GetDependencies(), *world);
        if (!staged)
            return Result::Failure(staged.GetError());
        const auto published = world->CommitPreparedReplacement(std::move(staged.GetValue()));
        if (!published.m_bPublished)
            return Result::Failure("could not publish the Play world");
        return Result::Success(std::move(world));
    }
    bool EditorSceneDocument::IsDirty() const
    {
        return m_Impl->Dirty();
    }
    bool EditorSceneDocument::CanUndo() const noexcept
    {
        return !m_Impl->m_Group && m_Impl->m_Cursor != 0;
    }
    bool EditorSceneDocument::CanRedo() const noexcept
    {
        return !m_Impl->m_Group && m_Impl->m_Cursor < m_Impl->m_History.size();
    }
    const fs::path& EditorSceneDocument::GetPath() const noexcept
    {
        return m_Impl->m_Path;
    }
    Ant::Guid EditorSceneDocument::GetSceneId() const noexcept
    {
        return m_Impl->m_SceneId;
    }
    std::string_view EditorSceneDocument::GetLegacyGameplayBindingDigest() const noexcept
    {
        const auto* scene = m_Impl->Snapshot();
        return scene ? std::string_view(scene->m_LegacyGameplayBindingDigest) : std::string_view{};
    }
    bool EditorSceneDocument::HasPendingGameplayUpgrade() const noexcept
    {
        return m_Impl->m_LegacyGameplayUpgradePending;
    }
    EditorEditTiming EditorSceneDocument::GetLastEditTiming() const noexcept { return m_Impl->m_Timing; }
    std::size_t EditorSceneDocument::GetHistoryBytes() const noexcept { return m_Impl->m_HistoryBytes; }

    std::vector<EditorSceneDocument::HistoryEntry> EditorSceneDocument::History() const
    {
        if(!IsOpen()) return {};
        const auto& state=*m_Impl;
        const auto& edits=state.m_History;
        const auto initial=edits.empty() ? state.m_ContentVersion : edits.front()->m_VersionBefore;
        std::vector<HistoryEntry> out;
        out.reserve(edits.size()+1);
        const auto saved=[&](std::uint64_t version){
            return state.m_CleanDigest.has_value() && version==state.m_CleanVersion;
        };
        out.push_back({initial,"Earliest available state",0,state.m_Cursor==0,saved(initial)});
        for(const auto& item:edits)
        {
            const auto n=item->m_Transforms.size();
            std::string label=item->m_Description;
            if(item->m_Prefab) label="Update prefab asset";
            else if(item->m_Actor)
                label=(item->m_Actor->m_Insert?"Add ":"Delete ")+item->m_Actor->m_Actor.m_Label;
            else if(n && label.empty()) label=n==1?"Transform object":"Transform "+std::to_string(n)+" objects";
            else if(item->m_ManagedScalar) label="Edit script field";
            else if(item->m_Property.m_Name=="DebugLabel") label="Rename actor";
            else if(!item->m_Property.m_Name.empty()) label="Set "+item->m_Property.m_Name;
            else if(label.empty()) label="Edit level";
            out.push_back({item->m_VersionAfter,std::move(label),item->Cost(),
                state.m_Cursor==out.size(),saved(item->m_VersionAfter),bool(item->m_Prefab)});
        }
        return out;
    }

    Ant::Status EditorSceneDocument::RestoreHistory(Ant::Guid scene,std::uint64_t version)
    {
        if(!IsOpen() || scene!=GetSceneId() || m_Impl->m_Context.IsPlaying() || IsTransactionActive())
            return Ant::Status::Failure("Finish the current edit and select the original level");
        if(auto synced=m_Impl->SyncExternalChanges();!synced) return synced;
        const auto rows=History();
        const auto found=std::ranges::find(rows,version,&HistoryEntry::m_Version);
        if(found==rows.end()) return Ant::Status::Failure("This edit is no longer in the history");
        const auto index=std::size_t(found-rows.begin());
        const auto start=m_Impl->m_Cursor;
        for(auto k=std::min(index,start);k<std::max(index,start);++k)
            if(m_Impl->m_History[k]->m_Prefab)
                return Ant::Status::Failure("Step through prefab file changes individually with Undo or Redo");
        while(m_Impl->m_Cursor!=index)
        {
            if (auto result=m_Impl->Replay(index>m_Impl->m_Cursor);!result)
                return Ant::Status::Failure("History stopped at step "+std::to_string(m_Impl->m_Cursor)+
                                            ". "+result.GetError());
        }
        return Ant::Status::Success();
    }

    Ant::Result<std::string, std::string> EditorSceneDocument::GetCanonicalScene()
    {
        using Result = Ant::Result<std::string, std::string>;
        const auto synced = m_Impl->SyncExternalChanges();
        if (!synced)
            return Result::Failure(synced.GetError());
        const auto image = m_Impl->EnsureImage();
        return image ? Result::Success(m_Impl->m_Image) : Result::Failure(image.GetError());
    }

    std::string EditorSceneDocument::GetOpenedDiskFingerprint() const
    {
        return m_Impl->m_DiskDigest ? m_Impl->m_DiskDigest->ToHexString() : "missing";
    }
    SceneObjectId EditorSceneDocument::GetSelectedActorId() const noexcept
    {
        return m_Impl->Selection();
    }

    std::vector<SceneObjectId> EditorSceneDocument::GetSelectedActorIds() const
    {
        auto ids = m_Impl->AdditionalSelection();
        if (const auto primary = m_Impl->Selection(); primary.IsValid())
            ids.push_back(primary);
        return ids;
    }

    Ant::Status EditorSceneDocument::SelectActor(SceneObjectId id)
    {
        if (id.IsValid() &&
            !m_Impl->m_Context.GetWorld().GetSceneObjectRegistry().ResolveActor(id).IsResolved())
            return Ant::Status::Failure("selected Actor was not found in the document");
        m_Impl->RestoreSelection(id);
        return Ant::Status::Success();
    }

    void EditorSceneDocument::Impl::Reset()
    {
        m_Context.GetAssetManager().RetireLedgerForTeardown(std::move(m_Ledger));
        m_Context.GetAssetManager().DrainDeferredRetiredReleases();
        m_SceneId = {};
        m_Path.clear();
        m_Image.clear();
        m_Snapshot.Reset();
        m_Working.reset();
        m_Index.reset();
        ResetCleanFields();
        m_ImageInvalid = false;
        m_CleanDigest.reset();
        m_DiskDigest.reset();
        m_DiskRegistryRevision = 0;
        m_StorageUncertain = false;
        m_LegacyGameplayUpgradePending = false;
        m_RecoveryOperation = {};
        m_Group.reset();
        m_RecoveryFile = {};
        m_RestoredFile = {};
        ClearHistory();
    }

    Ant::Result<std::vector<EditorSceneDocument::Reference>, std::string>
    EditorSceneDocument::FindReferences(std::string_view value)
    {
        using Result=Ant::Result<std::vector<Reference>,std::string>;
        if (auto sync=m_Impl->SyncExternalChanges(); !sync) return Result::Failure(sync.GetError());
        const auto* scene=m_Impl->Snapshot();
        if (!scene) return Result::Failure("open a scene before looking up references");
        const auto& registry=m_Impl->m_Context.GetAssetRegistry();
        std::vector<Reference> matches;
        const auto scan=[&](const SceneActorRecord& actor,const auto& record) {
            for (const auto& property:record.m_Properties)
            {
                Reference row{actor.m_Id,record.m_Id,actor.m_Label,property.m_Name};
                if (property.m_Value.GetType()==Ant::Reflection::PropertyValueType::AssetReference)
                {
                    const auto parsed=Ant::Asset::AssetReference::Parse(property.m_Value.AsAssetReference().m_Path);
                    if (!parsed || !parsed.GetValue().IsValid()) continue;
                    const auto& asset=parsed.GetValue();
                    const auto* found=asset.IsPersistent()?registry.FindById(asset.GetId()):registry.FindByPath(asset.GetAssetPath());
                    row.m_Asset=true;
                    row.m_Path=asset.GetPath();
                    if (found) row.m_Id=found->m_Id.ToString();
                    else if (asset.IsPersistent()) row.m_Id=asset.GetId().ToString();
                    row.m_Missing=!found;
                }
                else if (property.m_Value.GetType()==Ant::Reflection::PropertyValueType::SceneObjectReference)
                {
                    const auto id=property.m_Value.AsSceneObjectReference().m_Id;
                    if (!id.IsValid()) continue;
                    row.m_Id=id.ToString();
                    const auto& objects=m_Impl->m_Context.GetWorld().GetSceneObjectRegistry();
                    row.m_Missing=!objects.ResolveActor(id).IsResolved() && !objects.ResolveComponent(id).IsResolved();
                }
                else continue;
                if (value.empty() || value==row.m_Path || value==row.m_Id ||
                    (value=="missing" && row.m_Missing))
                    matches.push_back(std::move(row));
            }
        };
        for (const auto& actor:scene->m_Actors)
        {
            scan(actor,actor);
            for (const auto& component:actor.m_Components) scan(actor,component);
        }
        return Result::Success(std::move(matches));
    }

    Ant::Status EditorSceneDocument::ReplaceReferences(std::string_view from,std::string_view to,
                                                        std::vector<Reference>& affected)
    {
        if (from.empty() || to.empty() || from=="missing" || from==to)
            return Ant::Status::Failure("replacement needs two distinct asset paths or IDs");
        const auto next=Ant::Asset::AssetReference::Parse(to);
        const auto& registry=m_Impl->m_Context.GetAssetRegistry();
        const auto id=Ant::Asset::AssetId::Parse(to);
        const auto* target=id && id.GetValue().IsPersistent() ? registry.FindById(id.GetValue()) :
            next && next.GetValue().IsValid() ? registry.FindByPath(next.GetValue().GetAssetPath()) : nullptr;
        if (!target) return Ant::Status::Failure("replacement asset was not found in the current project");
        auto matches=FindReferences(from);
        if (!matches) return Ant::Status::Failure(matches.GetError());
        if (matches.GetValue().empty()) return Ant::Status::Failure("no references matched the source");
        const auto replacement=Ant::Asset::AssetReference::FromIdAndPath(target->m_Id,target->m_Path,target->m_Type);
        const auto property=Ant::Reflection::PropertyValue::FromAssetReference(replacement.ToSerializedString());
        const auto status=m_Impl->Apply([&](auto& document,auto&) {
            for (const auto& ref:matches.GetValue())
            {
                if (!ref.m_Asset) return Ant::Status::Failure("use a scene object edit for object references");
                const auto original=Ant::Asset::AssetId::Parse(ref.m_Id);
                const auto* old=original?registry.FindById(original.GetValue()):nullptr;
                if (old && (old->m_Type!=target->m_Type || old->m_Id==target->m_Id))
                    return Ant::Status::Failure("replacement asset type or identity conflicts at "+ref.m_Target.ToString());
                bool changed=false;
                const auto write=SceneEdits::WriteProperty(document,m_Impl->Services(),ref.m_Target,
                                                            ref.m_Field,property,&changed);
                if (!write || !changed) return Ant::Status::Failure(ref.m_Target.ToString()+"."+ref.m_Field+
                    (write?" already matches":" "+write.GetError()));
                if (auto tracked=m_Impl->TrackPrefabProperty(document,ref.m_Target,ref.m_Field); !tracked)
                    return tracked;
            }
            return Ant::Status::Success();
        });
        if (status) affected=std::move(matches.GetValue());
        return status;
    }

    Ant::Status EditorSceneDocument::PaintFoliage(const Brush& brush,std::vector<Placement>& placed)
    {
        using namespace Ant::Math;
        using PV=Ant::Reflection::PropertyValue;
        if (brush.m_Count<1 || brush.m_Count>512 || !brush.m_Species || brush.m_Species>65535 ||
            brush.m_Layers.empty() || brush.m_Layers.size()>3 || brush.m_Center.ContainsNaN() ||
            !(brush.m_Radius>=0 && brush.m_Radius<=1000 && brush.m_Spacing>=0 && brush.m_Spacing<=1000 &&
              brush.m_Scale>0 && brush.m_Scale<=100 && std::isfinite(brush.m_Yaw)))
            return Ant::Status::Failure("invalid foliage brush or layer count");
        for (const auto& disk:brush.m_Exclude)
            if (disk.ContainsNaN() || disk.Z()<0) return Ant::Status::Failure("invalid exclusion disk");
        std::vector<std::string> meshes;
        const auto& registry=m_Impl->m_Context.GetAssetRegistry();
        for (const auto& layer:brush.m_Layers)
        {
            const auto path=Ant::Asset::AssetPath::Parse(layer.m_Path);
            const auto* mesh=path ? registry.FindByPath(path.GetValue()) : nullptr;
            if (!mesh || mesh->m_Type!=Ant::Asset::AssetType::StaticMesh ||
                !(layer.m_Distance>=0 && layer.m_Distance<=100000))
                return Ant::Status::Failure("invalid foliage mesh or distance "+layer.m_Path);
            meshes.push_back(Ant::Asset::AssetReference::FromIdAndPath(
                mesh->m_Id,mesh->m_Path,mesh->m_Type).ToSerializedString());
        }
        Ant::Game::GameplayQueries ground(m_Impl->m_Context.GetWorld(),&m_Impl->m_Context.GetAssetManager());
        auto state=brush.m_Seed;
        const auto draw=[&]() {
            state=state*1664525u+1013904223u;
            return static_cast<double>(state>>8)/16777216.;
        };
        const auto close=[](Vector3 point,double x,double y,double radius) {
            const double dx=x-point.X(),dy=y-point.Y();
            return dx*dx+dy*dy<radius*radius;
        };
        std::vector<Placement> points;
        for (unsigned candidate=0;candidate<brush.m_Count*12 && points.size()<brush.m_Count;++candidate)
        {
            const double radius=brush.m_Radius*std::sqrt(draw()), theta=draw()*6.283185307179586;
            const double x=brush.m_Center.X()+std::cos(theta)*radius, y=brush.m_Center.Y()+std::sin(theta)*radius;
            const double yaw=brush.m_Yaw+(brush.m_Radius>0 ? draw()*360 : 0);
            const double scale=brush.m_Scale*(brush.m_Radius>0?.86+.28*draw():1.);
            if (std::ranges::any_of(brush.m_Exclude,[&](Vector3 disk) { return close(disk,x,y,disk.Z()); }) ||
                std::ranges::any_of(points,[&](const Placement& p) {return close(p.m_Transform.GetPosition(),x,y,brush.m_Spacing);}))
                continue;
            double z=brush.m_Center.Z();
            if (brush.m_bProject)
            {
                const auto hit=ground.Raycast({x,y,z+2.},Vector3::DownVector(),8.,
                    static_cast<std::uint8_t>(Ant::Scene::CollisionKind::Block));
                if (!hit || hit->m_Normal.Z()<.65) continue;
                z=hit->m_Point.Z();
            }
            points.push_back({{},Transform({x,y,z},Quaternion::FromAxisAngleDegrees(Vector3::UnitZ(),yaw),
                {scale,scale,scale}),state});
            if (brush.m_Radius==0) break;
        }
        if (points.empty()) return Ant::Status::Failure("no valid placements outside the exclusion disks");
        const auto status=m_Impl->Apply([&](auto& document,auto& selection) {
            for (auto& point:points)
            {
                const auto services=m_Impl->Services();
                const auto label=brush.m_Label+" "+std::to_string(point.m_Seed);
                auto add=SceneEdits::AddActor(document,services,label,nullptr,selection);
                if (!add) return add;
                point.m_Id=selection;
                auto& actor=document.m_Actors.back();
                auto root=SceneEdits::WriteProperty(document,services,actor.m_RootComponentId,"RelativeTransform",
                                                     PV::FromTransform(point.m_Transform));
                if (!root) return root;
                for (std::size_t i=0;i<meshes.size();++i)
                {
                    auto attached=SceneEdits::AddComponent(document,services,point.m_Id,"FoliageComponent");
                    if (!attached) return attached;
                    const auto target=actor.m_Components.back().m_Id;
                    for (const auto& [field,value]:std::array<std::pair<std::string_view,PV>,5>{{
                        {"StaticMesh",PV::FromAssetReference(meshes[i])},{"Species",PV::FromUInt64(brush.m_Species)},
                        {"PlantSeed",PV::FromUInt64(point.m_Seed)},{"DetailLayer",PV::FromUInt64(i)},
                        {"CullDistance",PV::FromFloat(brush.m_Layers[i].m_Distance)}}})
                    {
                        auto write=SceneEdits::WriteProperty(document,services,target,field,value);
                        if (!write) return write;
                    }
                }
            }
            return Ant::Status::Success();
        });
        if (status) placed=std::move(points);
        return status;
    }

    Ant::Result<EditorSceneDocument::PosePreview,std::string> EditorSceneDocument::PreviewPose(
        SceneObjectId target,std::string_view clip,double seconds)
    {
        using Result=Ant::Result<PosePreview,std::string>;
        if (m_Impl->m_Context.IsPlaying() || !std::isfinite(seconds) || seconds<0)
            return Result::Failure("pose preview requires an edit world and a finite nonnegative time");
        auto& context=m_Impl->m_Context;
        auto& world=context.GetWorld();
        const auto object=world.GetSceneObjectRegistry().ResolveComponent(target);
        if (!object.IsResolved() || !object.m_Component || !object.m_Component->GetOwner())
            return Result::Failure("pose target is not a scene component");
        auto* component=dynamic_cast<Ant::Scene::StaticMeshComponent*>(world.ResolveComponent(
            object.m_Component->GetOwner()->GetHandle(),object.m_Component->GetHandle()));
        if (!component) return Result::Failure("pose target must be a mesh component");
        const auto mesh=context.GetAssetManager().ResolveStaticMesh(component->GetLoadedStaticMeshHandle());
        if (!mesh || !mesh->GetSkeleton()) return Result::Failure("mesh has no skeleton");
        PosePreview result;
        const auto& skeleton=*mesh->GetSkeleton();
        result.m_Joints=skeleton.m_Joints.size();
        std::size_t index=Ant::Asset::BindPoseClip;
        for (const auto& candidate:skeleton.m_Clips)
        {
            if (candidate.m_Name==clip) index=result.m_Clips.size();
            result.m_Clips.push_back(candidate.m_Name);
        }
        if (clip.empty()) { component->ClearSkinPose(); return Result::Success(std::move(result)); }
        if (index==Ant::Asset::BindPoseClip) return Result::Failure("unknown clip "+std::string(clip));
        result.m_Seconds=std::min(seconds,skeleton.m_Clips[index].m_Duration);
        auto pose=mesh->EvaluateSkinPose(index,result.m_Seconds,index,result.m_Seconds,0);
        if (!pose) return Result::Failure("selected motion sample was invalid");
        component->SetSkinPose(std::move(*pose));
        return Result::Success(std::move(result));
    }

    std::vector<EditorSceneDocument::Tab> EditorSceneDocument::Tabs() const
    {
        std::vector<Tab> tabs;
        if (IsOpen()) tabs.push_back({GetSceneId(),GetPath(),true,IsDirty()});
        for (const auto& entry : m_Inactive)
            tabs.push_back({entry.m_State->m_SceneId,entry.m_State->m_Path,false,entry.m_bDirty});
        return tabs;
    }

    bool EditorSceneDocument::HasDirtyBackgroundTab() const noexcept
    {
        return std::ranges::any_of(m_Inactive,&Suspended::m_bDirty);
    }

    Ant::Status EditorSceneDocument::OpenRepaired(const fs::path& input,std::string_view from,
                                                  std::string_view to,std::string& original)
    {
        if (IsDirty() || IsTransactionActive() || m_Impl->m_Context.IsPlaying())
            return Ant::Status::Failure("finish current editing before staging a repair");
        const auto located=m_Impl->Locate(input);
        if (!located) return Ant::Status::Failure(located.GetError());
        const auto& asset=located.GetValue();
        for (const auto& entry:m_Inactive)
            if (entry.m_State->m_Path==asset.m_SourceFile)
                return Ant::Status::Failure("another tab owns this scene");
        const auto& registry=m_Impl->m_Context.GetAssetRegistry();
        const auto missing=Ant::Asset::AssetPath::Parse(from);
        const auto replacement=Ant::Asset::AssetPath::Parse(to);
        if (!missing || !replacement || registry.FindByPath(missing.GetValue()))
            return Ant::Status::Failure("repair requires a missing path and a registered replacement path");
        const auto* target=registry.FindByPath(replacement.GetValue());
        if (!target || target->m_Type!=Ant::Asset::InferAssetTypeFromExtension(fs::path(from)))
            return Ant::Status::Failure("missing replacement or incompatible asset type");
        const auto bytes=ReadSceneText(asset.m_SourceFile);
        if (!bytes) return Ant::Status::Failure(bytes.GetError());
        auto parsed=PrepareSceneAssetDocument(SceneBytes(bytes.GetValue()),asset.m_Id,m_Impl->Services(),
                                               asset.m_SourceFile.string());
        if (!parsed) return Ant::Status::Failure(DescribeSceneFailure(parsed.GetError()));
        auto encoded=WriteSceneDocument(parsed.GetValue());
        if (!encoded) return Ant::Status::Failure(DescribeSceneFailure(encoded.GetError()));
        auto draft=parsed.GetValue().GetDocument();
        const auto ref=Ant::Asset::AssetReference::FromIdAndPath(target->m_Id,target->m_Path,target->m_Type);
        const auto value=Ant::Reflection::PropertyValue::FromAssetReference(ref.ToSerializedString());
        std::vector<std::pair<SceneObjectId,std::string>> hits;
        const auto collect=[&](const auto& record) {
            for (const auto& field : record.m_Properties)
            {
                if (field.m_Value.GetType()!=Ant::Reflection::PropertyValueType::AssetReference) continue;
                const auto old=Ant::Asset::AssetReference::Parse(field.m_Value.AsAssetReference().m_Path);
                if (old && old.GetValue().GetPath()==from &&
                    (!old.GetValue().IsPersistent() || !registry.FindById(old.GetValue().GetId())))
                    hits.emplace_back(record.m_Id,field.m_Name);
            }
        };
        for (const auto& actor:draft.m_Actors)
        {
            collect(actor);
            for (const auto& component:actor.m_Components) collect(component);
        }
        if (hits.empty()) return Ant::Status::Failure("no unresolved authored reference matched that path");
        for (const auto& [id,field] : hits)
        {
            if (auto changed=SceneEdits::WriteProperty(draft,m_Impl->Services(),id,field,value); !changed)
                return changed;
            if (auto tracked=m_Impl->TrackPrefabProperty(draft,id,field); !tracked) return tracked;
        }
        auto valid=ValidateSceneDocument(std::move(draft),m_Impl->Services());
        if (!valid) return Ant::Status::Failure(DescribeSceneFailure(valid.GetError()));
        auto canonical=WriteSceneDocument(valid.GetValue());
        if (!canonical) return Ant::Status::Failure(DescribeSceneFailure(canonical.GetError()));
        const auto disk=AtomicFileWriter::ComputeFingerprint(bytes.GetValue());
        const auto clean=AtomicFileWriter::ComputeFingerprint(encoded.GetValue());
        // Resolve the replacement and every other dependency before exposing this working copy.
        // The original file remains authoritative until a fingerprint-checked Save.
        auto installed=m_Impl->Install(std::move(valid.GetValue()),SceneAssetPublication::InMemory,
                                       nullptr,canonical.GetValue(),asset.m_SourceFile,false);
        if (!installed) return installed;
        original=std::move(encoded.GetValue());
        m_Impl->m_CleanDigest=clean;
        m_Impl->m_DiskDigest=disk;
        m_Impl->m_CleanVersion=0;
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::OpenTab(const fs::path& input)
    {
        if(auto pending=m_Impl->m_Context.Timeline().FlushWrites();!pending) return pending;
        if (IsTransactionActive() || m_Impl->m_Context.IsPlaying())
            return Ant::Status::Failure("finish the transaction or Play before opening another tab");
        auto located=m_Impl->Locate(input);
        if (!located) return Ant::Status::Failure(located.GetError());
        const auto& file=located.GetValue().m_SourceFile;
        if (file==GetPath()) return Ant::Status::Success();
        for (const auto& tab : m_Inactive)
            if (file==tab.m_State->m_Path) return SwitchTab(tab.m_State->m_SceneId);
        if (!IsOpen()) return Open(input);
        if (auto synced=m_Impl->SyncExternalChanges(); !synced) return synced;
        if (auto image=m_Impl->EnsureImage(); !image) return image;
        m_Inactive.reserve(m_Inactive.size()+1);
        auto fresh=Ant::MakeUnique<Impl>(m_Impl->m_Context);
        Suspended old{nullptr,m_Impl->Selection(),m_Impl->AdditionalSelection(),IsDirty()};
        old.m_State=std::exchange(m_Impl,std::move(fresh));
        auto status=Ant::Status::Success();
        try
        {
            status=Open(input,true);
        }
        catch (...)
        {
            m_Impl=std::move(old.m_State);
            throw;
        }
        if (!status)
        {
            m_Impl=std::move(old.m_State);
            return status;
        }
        m_Inactive.push_back(std::move(old));
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::SwitchTab(Ant::Guid scene)
    {
        if(auto pending=m_Impl->m_Context.Timeline().FlushWrites();!pending) return pending;
        if (IsTransactionActive() || m_Impl->m_Context.IsPlaying())
            return Ant::Status::Failure("finish the transaction or Play before switching tabs");
        if (scene==GetSceneId()) return Ant::Status::Success();
        const auto target=std::ranges::find_if(m_Inactive,[&](const Suspended& entry) {
            return entry.m_State->m_SceneId==scene;
        });
        if (target==m_Inactive.end()) return Ant::Status::Failure("unknown editor tab");
        if (auto synced=m_Impl->SyncExternalChanges(); !synced) return synced;
        if (auto image=m_Impl->EnsureImage(); !image) return image;
        Suspended outgoing{nullptr,m_Impl->Selection(),m_Impl->AdditionalSelection(),IsDirty()};
        auto& next=*target->m_State;
        auto& world=next.m_Context.GetWorld();
        auto candidate=ValidateSceneDocument(Impl::Document(*next.Snapshot()),next.Services());
        if (!candidate) return Ant::Status::Failure(DescribeSceneFailure(candidate.GetError()));
        if (auto valid=next.ValidatePrefabAssets(candidate.GetValue().GetDocument()); !valid) return valid;
        std::vector<Ant::Scene::ActorHandle> handles;
        handles.reserve(target->m_Additional.size());
        auto prepared=PrepareSceneInWorld(std::move(candidate.GetValue()),next.Services(),
                                          next.m_Ledger.GetDependencies(),world);
        if (!prepared) return Ant::Status::Failure(prepared.GetError());
        // Do all fallible work before replacing the active world. History, undo cursor, dependency
        // ledger and disk fingerprint stay with their document across a tab switch.
        const auto published=world.CommitPreparedReplacement(std::move(prepared.GetValue()));
        if (!published.m_bPublished) return Ant::Status::Failure("tab activation failed");
        next.m_WorldRevision=published.m_bAuthoredMutationDuringActivation ? 0 : published.m_PublishedMutationRevision;
        outgoing.m_State=std::exchange(m_Impl,std::move(target->m_State));
        next.RestoreSelection(target->m_Selection,target->m_Additional,std::move(handles));
        *target=std::move(outgoing);
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::CloseTab(Ant::Guid scene, bool discard)
    {
        if(auto pending=m_Impl->m_Context.Timeline().FlushWrites();!pending) return pending;
        if (m_Impl->m_Context.IsPlaying() || IsTransactionActive())
            return Ant::Status::Failure("finish the transaction or Play before closing tabs");
        if (scene==GetSceneId())
        {
            if (m_Inactive.empty()) return Ant::Status::Failure("the last scene must stay open");
            if (!discard && IsDirty()) return Ant::Status::Failure("save or discard the active tab first");
            if (auto status=SwitchTab(m_Inactive.back().m_State->m_SceneId); !status) return status;
        }
        const auto found=std::ranges::find_if(m_Inactive,[&](const Suspended& entry){
            return entry.m_State->m_SceneId==scene;
        });
        if (found==m_Inactive.end()) return Ant::Status::Failure("unknown editor tab");
        if (!discard && found->m_bDirty) return Ant::Status::Failure("cannot close an unsaved tab");
        if (discard) found->m_State->RetireOwnRecovery();
        found->m_State->Reset();
        m_Inactive.erase(found);
        return Ant::Status::Success();
    }

    void EditorSceneDocument::ResetForProject()
    {
        m_Clipboard.Reset();
        for (auto& tab : m_Inactive) tab.m_State->Reset();
        m_Inactive.clear();
        m_Impl->Reset();
    }

    Ant::Result<Ant::Asset::AssetData, std::string> EditorSceneDocument::Impl::Locate(
        const fs::path& input) const
    {
        using namespace Ant::Asset;
        using Result = Ant::Result<AssetData, std::string>;
        const auto& project = m_Context.GetProjectContext();
        if (project.GetProjectFile().empty())
            return Result::Failure("open an engine project first");
        if (input.empty() || InferAssetTypeFromExtension(input) != AssetType::Scene)
            return Result::Failure("scene path must end in .antscene");
        const auto file = Ant::Project::NormalizeProjectPath(
            input.is_absolute() ? input : project.GetProjectRoot() / input);
        const auto logical = project.MakeAssetPath(file);
        if (!logical.IsValid())
            return Result::Failure(logical.GetErrorMessage());
        if (const auto* existing = m_Context.GetAssetRegistry().FindByPath(logical.m_Path))
            return Result::Success(*existing);
        AssetData data;
        data.m_Path = logical.m_Path;
        data.m_Type = AssetType::Scene;
        data.m_SourceFile = file;
        data.m_DisplayName = file.stem().string();
        return Result::Success(std::move(data));
    }

    Ant::Status EditorSceneDocument::Impl::Install(Validated&& document, SceneAssetPublication mode,
                                                   const Ant::Asset::AssetData* asset,
                                                   std::string_view source, fs::path path,
                                                   bool recovery, bool reuseDependencies, bool migratedGameplay)
    {
        const auto prefabs = ValidatePrefabAssets(document.GetDocument());
        if (!prefabs)
            return prefabs;
        const auto sceneId = document.GetDocument().m_SceneId;
        auto selection = sceneId == m_SceneId ? Selection() : Id{};
        const auto& actors = document.GetDocument().m_Actors;
        if (std::none_of(actors.begin(), actors.end(),
                         [&](const auto& actor) { return actor.m_Id == selection; }))
            selection = actors.empty() ? Id{} : actors.front().m_Id;
        auto canonical = WriteSceneDocument(document);
        if (!canonical)
            return Ant::Status::Failure(DescribeSceneFailure(canonical.GetError()));
        auto& image = canonical.GetValue();
        auto snapshot = document.GetDocumentSnapshot();
        const auto bytes = source.empty() || migratedGameplay ? std::string_view(image) : source;
        std::uint64_t worldRevision;
        if (reuseDependencies)
        {
            auto& world = m_Context.GetWorld();
            auto prepared = PrepareSceneInWorld(std::move(document), Services(), m_Ledger.GetDependencies(), world);
            if (!prepared)
                return Ant::Status::Failure(prepared.GetError());
            const auto published = world.CommitPreparedReplacement(std::move(prepared.GetValue()));
            if (!published.m_bPublished)
                return Ant::Status::Failure("the reopened scene could not replace the live World");
            worldRevision = published.m_bAuthoredMutationDuringActivation ? 0 : published.m_PublishedMutationRevision;
        }
        else
        {
            auto pending = SceneDocumentPublication::Prepare(m_Context, m_Ledger, std::move(document),
                                                             bytes, mode, asset, true);
            if (!pending)
                return Ant::Status::Failure(pending.GetError());
            const auto published = pending.GetValue().Publish();
            if (!published)
                return published;
            worldRevision = pending.GetValue().GetAuthoredRevision();
        }
        m_Context.ReleaseWorldAssetAcquisitions();
        m_SceneId = sceneId;
        m_Path.swap(path);
        AcceptImage(image, std::move(snapshot));
        m_ContentVersion = m_CleanVersion = ++m_NextContentVersion;
        m_CleanDigest = recovery ? std::nullopt : std::optional(m_ImageDigest);
        m_DiskDigest = m_Path.empty() ? std::nullopt
                                      : std::optional(AtomicFileWriter::ComputeFingerprint(source));
        m_DiskRegistryRevision = m_Context.GetAssetRegistry().GetRevision();
        m_StorageUncertain = false;
        m_LegacyGameplayUpgradePending = migratedGameplay;
        m_WorldRevision = worldRevision;
        ClearHistory();
        RestoreSelection(selection);
        if (!recovery)
            RetireOwnRecovery();
        m_Context.GetAssetBrowserModel().RefreshFromRegistry();
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::SaveNamedTabs()
    {
        if(IsTransactionActive() || m_Impl->m_Context.IsPlaying())
            return Ant::Status::Failure("Stop Play and finish the active edit before saving levels");
        const auto tabs=Tabs();
        for(const auto& tab:tabs)
            if(tab.m_bDirty && tab.m_Path.empty())
                return Ant::Status::Failure("Use Save As to name each modified untitled level before saving all");
        const auto active=GetSceneId();
        for(const auto& tab:tabs)
        {
            if(!tab.m_bDirty) continue;
            if(auto status=SwitchTab(tab.m_Scene);!status) return status;
            if(auto status=Save();!status) return status;
        }
        return SwitchTab(active);
    }

    Ant::Status EditorSceneDocument::New(bool discard)
    {
        if(auto pending=m_Impl->m_Context.Timeline().FlushWrites();!pending) return pending;
        if (IsTransactionActive())
            return Ant::Status::Failure("finish the active transaction first");
        if (!discard && IsDirty())
            return Ant::Status::Failure("the current scene has unsaved changes");
        SceneDocument draft;
        draft.m_SceneId = Ant::Guid::NewGuid();
        auto validated = ValidateSceneDocument(std::move(draft), m_Impl->Services());
        if (!validated)
            return Ant::Status::Failure(DescribeSceneFailure(validated.GetError()));
        return m_Impl->Install(std::move(validated.GetValue()), SceneAssetPublication::InMemory,
                               nullptr, {}, {}, false);
    }

    void EditorSceneDocument::OnMaterialRebind(std::uint64_t previous, std::uint64_t published) noexcept
    {
        // A committed material-only publication refreshes the loaded material
        // and its texture acquisitions in place. The level's own descriptor,
        // dependency edges and handles are unchanged. Never cross a rescan.
        if(m_Impl->m_Context.GetAssetRegistry().GetRevision()!=published) return;
        const auto advance=[&](Impl& tab){
            if(tab.m_DiskRegistryRevision==previous && tab.m_Ledger.GetScene())
                tab.m_DiskRegistryRevision=published;
        };
        advance(*m_Impl);
        for(auto& tab:m_Inactive) advance(*tab.m_State);
    }

    Ant::Status EditorSceneDocument::Open(const fs::path& input, bool discard)
    {
        if(auto pending=m_Impl->m_Context.Timeline().FlushWrites();!pending) return pending;
        m_Impl->m_Timing = {};
        if (IsTransactionActive())
            return Ant::Status::Failure("finish the active transaction first");
        if (!discard && IsDirty())
            return Ant::Status::Failure("the current scene has unsaved changes");
        auto located = m_Impl->Locate(input);
        if (!located)
            return Ant::Status::Failure(located.GetError());
        auto& asset = located.GetValue();
        for (const auto& entry : m_Inactive)
            if (entry.m_State->m_Path == asset.m_SourceFile)
                return Ant::Status::Failure("scene is already open in another tab");
        auto bytes = ReadSceneText(asset.m_SourceFile);
        if (!bytes)
            return Ant::Status::Failure(bytes.GetError());
        const bool registered =
            m_Impl->m_Context.GetAssetRegistry().FindByPath(asset.m_Path) != nullptr;
        if (!registered)
        {
            auto metadataPath = asset.m_SourceFile;
            metadataPath.replace_extension(".antmeta");
            std::error_code error;
            if (fs::exists(metadataPath, error))
            {
                auto meta = Ant::Asset::AssetMetadataSerializer::LoadFromFile(metadataPath);
                if (!meta.IsValid() || meta.m_Metadata.m_Type != Ant::Asset::AssetType::Scene)
                    return Ant::Status::Failure("scene metadata is invalid: " +
                                                metadataPath.string());
                asset.m_Id = meta.m_Metadata.m_Id;
                asset.m_bHasPersistentMetadata = true;
                asset.m_Tags = std::move(meta.m_Metadata.m_Tags);
            }
            if (error)
                return Ant::Status::Failure(error.message());
        }
        const auto& context = m_Impl->m_Context;
        const auto* ledgerRoot = m_Impl->m_Ledger.GetScene();
        const bool reuseDependencies = registered && !m_Impl->m_LegacyGameplayUpgradePending &&
            asset.m_SourceFile == m_Impl->m_Path &&
            !m_Impl->m_ImageInvalid && m_Impl->m_CleanDigest && m_Impl->m_ImageDigest == *m_Impl->m_CleanDigest &&
            !m_Impl->m_StorageUncertain && m_Impl->m_WorldRevision == context.GetWorld().GetMutationRevision() &&
            m_Impl->m_DiskRegistryRevision == context.GetAssetRegistry().GetRevision() && ledgerRoot &&
            ledgerRoot->m_Reference.GetId() == asset.m_Id && context.GetAssetManager().IsLoaded(ledgerRoot->m_Handle) &&
            m_Impl->m_DiskDigest && AtomicFileWriter::ComputeFingerprint(bytes.GetValue()) == *m_Impl->m_DiskDigest &&
            std::ranges::all_of(m_Impl->m_Ledger.GetDependencies(), [&](const auto& dependency) {
                return context.GetAssetManager().IsLoaded(dependency.m_Handle);
            });
        auto validated = [&] {
            Impl::EditTimer timer(m_Impl->m_Timing.m_ValidationMs);
            if (reuseDependencies)
            {
                m_Impl->m_Timing.m_ReusedDependencies=true;
            // The source bytes and Registry have already been validated at the savepoint.
                // Reopen still builds a new World and resets its selection and history.
                return ValidateSceneDocument(Impl::Document(*m_Impl->Snapshot()), m_Impl->Services());
            }
            return PrepareSceneAssetDocument(SceneBytes(bytes.GetValue()), asset.m_Id,
                m_Impl->Services(), asset.m_SourceFile.string());
        }();
        if (!validated)
            return Ant::Status::Failure(DescribeSceneFailure(validated.GetError()));
        if (!asset.m_Id.IsPersistent())
            asset.m_Id =
                Ant::Asset::AssetId::Persistent(validated.GetValue().GetDocument().m_SceneId)
                    .GetValue();
        bool migrated = false;
        try
        {
            const auto& original = validated.GetValue().GetDocument();
            const auto id = original.m_SceneId.ToString();
            const auto legacy = Ant::Game::ReadLegacyGameplayBindings(context.GetGameplayConfigurationPath(), id);
            if (legacy && legacy->UseSidecar(original.m_LegacyGameplayBindingDigest, id))
            {
                if (!legacy->m_Components.empty()) m_Impl->m_Context.EnsureManagedComponentSchema();
                auto draft = original;
                ImportLegacyGameplayBindings(draft, *legacy, context.GetManagedComponentSchema());
                validated = ValidateSceneDocument(std::move(draft), m_Impl->Services());
                if (!validated) return Ant::Status::Failure(DescribeSceneFailure(validated.GetError()));
                migrated = true;
            }
        }
        catch (const std::exception& error)
        {
            return Ant::Status::Failure(error.what());
        }
        Impl::EditTimer timer(m_Impl->m_Timing.m_WorldPublicationMs);
        EditorSceneImports imports(m_Impl->m_Context, registered && !reuseDependencies && !migrated);
        auto opened = m_Impl->Install(std::move(validated.GetValue()),
                               registered ? SceneAssetPublication::ExistingFile
                                          : SceneAssetPublication::NewFile,
                               &asset, bytes.GetValue(), asset.m_SourceFile, false, reuseDependencies && !migrated, migrated);
        if (opened) imports.PublishPreviews();
        return opened;
    }

    Ant::Status EditorSceneDocument::OpenStartup(bool discard)
    {
        const auto& project = m_Impl->m_Context.GetProjectContext();
        if (project.GetProjectFile().empty())
            return Ant::Status::Failure("no project is open");
        const auto& reference = project.GetDescriptor().m_StartupScene;
        if (!reference.IsValid())
            return New(discard);
        const auto resolved = project.ResolveAssetPath(reference.GetAssetPath());
        if (!resolved.IsValid())
            return Ant::Status::Failure(resolved.GetErrorMessage());
        return Open(resolved.m_Path, discard);
    }

    Ant::Status EditorSceneDocument::Reopen(bool discard)
    {
        if (m_Impl->m_Path.empty())
            return Ant::Status::Failure("the scene has no saved path");
        return Open(m_Impl->m_Path, discard);
    }

    Ant::Status EditorSceneDocument::Impl::Store(const fs::path& input, bool saveAs)
    {
        m_Timing = {};
        EditTimer timer(m_Timing.m_SaveMs);
        if(saveAs) if(auto pending=m_Context.Timeline().FlushWrites();!pending) return pending;
        if (m_Group)
            return Ant::Status::Failure("finish the active transaction before saving");
        if (input.empty())
            return Ant::Status::Failure("choose a .antscene path with Save As first");
        const auto synced = SyncExternalChanges();
        if (!synced)
            return synced;
        auto located = Locate(input);
        if (!located)
            return Ant::Status::Failure(located.GetError());
        auto& asset = located.GetValue();
        const bool same = !m_Path.empty() && asset.m_SourceFile == m_Path;
        const bool install = saveAs && !same;
        const bool fork = install && (!m_Path.empty() || !m_CleanDigest);
        if (m_StorageUncertain && !install)
            return Ant::Status::Failure(
                "the previous save outcome is uncertain; reopen the file or save a copy");
        if (install)
        {
            std::error_code error;
            auto sidecar = asset.m_SourceFile;
            sidecar.replace_extension(".antmeta");
            if (m_Context.GetAssetRegistry().FindByPath(asset.m_Path) || fs::exists(sidecar, error))
                return Ant::Status::Failure(
                    "the Save As destination or its metadata already exists");
            if (error)
                return Ant::Status::Failure(error.message());
        }

        Document draft;
        {
            EditTimer copyTimer(m_Timing.m_DocumentCopyMs);
            draft = *Snapshot();
        }
        auto selection = Selection();
        auto additional = AdditionalSelection();
        std::vector<Ant::Scene::ActorHandle> restored;
        restored.reserve(additional.size());
        if (fork)
            SceneEdits::Fork(draft, selection, additional);
        if (!draft.m_LegacyGameplayBindingDigest.empty())
        {
            try
            {
                const auto id = draft.m_SceneId.ToString();
                if (const auto legacy = Ant::Game::ReadLegacyGameplayBindings(m_Context.GetGameplayConfigurationPath(), id))
                    (void)legacy->UseSidecar(draft.m_LegacyGameplayBindingDigest, id);
            }
            catch (const std::exception& error) { return Ant::Status::Failure(error.what()); }
        }
        auto validated = [&] {
            EditTimer validator(m_Timing.m_ValidationMs);
            return ValidateSceneDocument(std::move(draft), Services());
        }();
        if (!validated)
            return Ant::Status::Failure(DescribeSceneFailure(validated.GetError()));
        auto snapshot = validated.GetValue().GetDocumentSnapshot();
        const auto prefabs = ValidatePrefabAssets(*snapshot);
        if (!prefabs)
            return prefabs;
        const auto sceneId = validated.GetValue().GetDocument().m_SceneId;
        if (install)
            asset.m_Id = Ant::Asset::AssetId::Persistent(sceneId).GetValue();
        auto encoded = WriteSceneDocument(validated.GetValue());
        if (!encoded)
            return Ant::Status::Failure(DescribeSceneFailure(encoded.GetError()));
        auto& bytes = encoded.GetValue();
        auto disk = PrepareWrite(asset.m_SourceFile, bytes, install);
        if (!disk)
            return Ant::Status::Failure(disk.GetError().m_Reason);
        if (!install &&
            (!m_DiskDigest || disk.GetValue().GetEvidence().m_Baseline.m_Content != *m_DiskDigest))
            return Ant::Status::Failure(
                "scene changed on disk since it was opened; reopen or save a copy");
        auto pending = SceneDocumentPublication::Prepare(
            m_Context, m_Ledger, std::move(validated.GetValue()), bytes,
            install ? SceneAssetPublication::NewFile : SceneAssetPublication::ExistingFile, &asset,
            fork);
        if (!pending)
            return Ant::Status::Failure(pending.GetError());
        const auto committed = AtomicFileWriter::Commit(std::move(disk.GetValue()));
        if (!committed.m_Result.IsCommitted())
        {
            m_StorageUncertain |=
                committed.m_Result.m_Outcome == Ant::IO::AtomicFileOutcome::Indeterminate;
            return Ant::Status::Failure(committed.m_Result.m_Reason + " (" +
                                        asset.m_SourceFile.string() + ")");
        }
        auto published = pending.GetValue().Publish();
        if (!published)
        {
            m_StorageUncertain = true;
            return Ant::Status::Failure("scene was written but could not be published; reopen " +
                                        asset.m_SourceFile.string());
        }
        m_SceneId = sceneId;
        m_Path.swap(asset.m_SourceFile);
        AcceptImage(bytes, std::move(snapshot));
        m_DiskDigest = m_CleanDigest = m_ImageDigest;
        m_DiskRegistryRevision = m_Context.GetAssetRegistry().GetRevision();
        m_CleanVersion = m_ContentVersion;
        m_StorageUncertain = false;
        m_LegacyGameplayUpgradePending = false;
        m_WorldRevision = pending.GetValue().GetAuthoredRevision();
        if (fork)
            ClearHistory();
        RestoreSelection(selection,additional,std::move(restored));
        RetireOwnRecovery();
        m_Context.GetAssetBrowserModel().RefreshFromRegistry();
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::Save()
    {
        return m_Impl->Store(m_Impl->m_Path, false);
    }
    Ant::Status EditorSceneDocument::SaveAs(const fs::path& path)
    {
        if (!m_Inactive.empty())
        {
            const auto destination=m_Impl->Locate(path);
            if (!destination) return Ant::Status::Failure(destination.GetError());
            for (const auto& entry:m_Inactive)
                if (entry.m_State->m_Path==destination.GetValue().m_SourceFile)
                    return Ant::Status::Failure("another tab owns the destination scene");
        }
        return m_Impl->Store(path, true);
    }
    Ant::Status EditorSceneDocument::Undo()
    {
        return m_Impl->Replay(false);
    }

    fs::path EditorSceneDocument::Impl::RecoveryPath() const
    {
        const auto& project = m_Context.GetProjectContext();
        if (project.GetProjectFile().empty())
            return {};
        const auto directory = project.GetProjectRoot() / "Saved" / "Recovery";
        if (!Ant::Project::IsPathInsideDirectory(directory, project.GetProjectRoot()))
            return {};
        return directory / ("AntEditor-" + m_SessionId.ToString() + ".antscene");
    }

    fs::path EditorSceneDocument::Impl::LatestRecovery() const
    {
        const auto slot = RecoveryPath();
        if (slot.empty())
            return {};
        std::error_code error;
        fs::path newest;
        fs::file_time_type stamp = fs::file_time_type::min();
        for (auto it = fs::directory_iterator(slot.parent_path(), error);
             !error && it != fs::directory_iterator(); it.increment(error))
        {
            const auto& item = *it;
            const auto& path = item.path();
            if (path.extension() != ".antscene" ||
                !path.filename().string().starts_with("AntEditor-"))
                continue;
            const auto status = item.symlink_status(error);
            if (error || !fs::is_regular_file(status))
                continue;
            const auto time = item.last_write_time(error);
            if (!error && (time > stamp || (time == stamp && path > newest)))
            {
                stamp = time;
                newest = path;
            }
        }
        return newest;
    }

    bool EditorSceneDocument::HasRecoverySnapshot() const
    {
        return !m_Impl->LatestRecovery().empty();
    }

    void EditorSceneDocument::DiscardOwnRecovery() noexcept
    {
        m_Impl->RetireOwnRecovery();
    }

    void EditorSceneDocument::Impl::RetireOwnRecovery() noexcept
    {
        auto retire = [](Ant::IO::FileSnapshotEvidence& evidence, Ant::Guid operation) noexcept {
            if (!evidence.m_bPresent)
                return;
            try
            {
                Ant::IO::AtomicPathAuthorizationRequest request;
                request.m_Path = evidence.m_CanonicalPath;
                request.m_Purpose = Ant::IO::AtomicPathPurpose::ExactObjectRemoval;
                request.m_Context = &evidence;
                request.m_Authorize =
                    [](void* user, const Ant::IO::AtomicPathAuthorizationView& view) noexcept {
                        const auto& expected = *static_cast<Ant::IO::FileSnapshotEvidence*>(user);
                        return view.m_File == expected.m_File &&
                               view.m_CanonicalPath == expected.m_CanonicalPath;
                    };
                auto path = AtomicFileWriter::AuthorizePath(request);
                if (path)
                {
                    auto removal = AtomicFileWriter::PrepareExactObjectRemoval(
                        std::move(path.GetValue()), operation, evidence.m_File, evidence.m_Content);
                    if (removal)
                        (void)removal.GetValue().Execute();
                }
            }
            catch (const std::exception&)
            {
                // A cleanup failure leaves an individually recoverable snapshot.
            }
            evidence = {};
        };
        retire(m_RecoveryFile, m_RecoveryOperation);
        retire(m_RestoredFile, m_SessionId);
    }

    Ant::Status EditorSceneDocument::WriteRecovery()
    {
        if (IsTransactionActive())
            return Ant::Status::Failure("finish the active transaction before writing recovery");
        const auto synced = m_Impl->SyncExternalChanges();
        if (!synced)
            return synced;
        const auto image = m_Impl->EnsureImage();
        if (!image)
            return image;
        const auto path = m_Impl->RecoveryPath();
        if (path.empty())
            return Ant::Status::Failure("no project recovery directory is available");
        std::error_code error;
        fs::create_directories(path.parent_path(), error);
        if (error)
            return Ant::Status::Failure(error.message());
        const bool exists = fs::exists(path, error);
        if (error)
            return Ant::Status::Failure(error.message());
        auto file = PrepareWrite(path, m_Impl->m_Image, !exists);
        if (!file)
            return Ant::Status::Failure(file.GetError().m_Reason);
        if (exists &&
            (!m_Impl->m_RecoveryFile.m_bPresent ||
             file.GetValue().GetEvidence().m_Baseline.m_File != m_Impl->m_RecoveryFile.m_File ||
             file.GetValue().GetEvidence().m_Baseline.m_Content !=
                 m_Impl->m_RecoveryFile.m_Content))
            return Ant::Status::Failure("recovery snapshot changed outside this session");
        auto committed = AtomicFileWriter::Commit(std::move(file.GetValue()));
        if (!committed.m_Result.IsCommitted())
            return Ant::Status::Failure(committed.m_Result.m_Reason);
        m_Impl->m_RecoveryOperation = committed.m_Result.m_Evidence.m_OperationId;
        m_Impl->m_RecoveryFile = std::move(committed.m_Result.m_Evidence.m_ObservedTarget);
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::Recover(bool discard)
    {
        if (IsTransactionActive())
            return Ant::Status::Failure("finish the active transaction first");
        if (!discard && IsDirty())
            return Ant::Status::Failure("the current scene has unsaved changes");
        auto path = m_Impl->LatestRecovery();
        if (path.empty())
            return Ant::Status::Failure("no recovery snapshot was found");
        Ant::IO::AtomicPathAuthorizationRequest inspection;
        inspection.m_Path = path;
        inspection.m_Purpose = Ant::IO::AtomicPathPurpose::ExactObjectRemoval;
        inspection.m_Context = &path;
        inspection.m_Authorize = [](void* supplied,
                                    const Ant::IO::AtomicPathAuthorizationView& view) noexcept {
            return view.m_bRegularFile && !view.m_bReparsePoint &&
                   view.m_CanonicalPath == *static_cast<const fs::path*>(supplied);
        };
        auto observed = AtomicFileWriter::AuthorizePath(inspection);
        if (!observed)
            return Ant::Status::Failure(observed.GetError().m_Reason);
        Ant::IO::FileSnapshotEvidence snapshot;
        snapshot.m_bPresent = true;
        snapshot.m_File = observed.GetValue().GetView().m_File;
        snapshot.m_CanonicalPath = observed.GetValue().GetView().m_CanonicalPath;
        observed.GetValue().Reset();
        auto bytes = ReadSceneText(path);
        if (!bytes)
            return Ant::Status::Failure(bytes.GetError());
        snapshot.m_Content = AtomicFileWriter::ComputeFingerprint(bytes.GetValue());
        auto validated = ParseMigrateValidateSceneDocument(
            SceneBytes(bytes.GetValue()), m_Impl->Services(), nullptr, path.string());
        if (!validated)
            return Ant::Status::Failure(DescribeSceneFailure(validated.GetError()));
        auto installed =
            m_Impl->Install(std::move(validated.GetValue()), SceneAssetPublication::InMemory,
                            nullptr, bytes.GetValue(), {}, true);
        if (installed)
            m_Impl->m_RestoredFile = std::move(snapshot);
        return installed;
    }
    Ant::Status EditorSceneDocument::Redo()
    {
        return m_Impl->Replay(true);
    }

    bool EditorSceneDocument::IsTransactionActive() const noexcept
    {
        return m_Impl->m_Group.has_value();
    }

    bool EditorSceneDocument::IsTransformGestureActive() const noexcept
    {
        return m_Impl->m_Group && m_Impl->m_Group->m_GestureSelectionRevision.has_value();
    }

    Ant::Status EditorSceneDocument::BeginTransformGesture()
    {
        auto& context=m_Impl->m_Context;
        if(IsTransactionActive() || context.IsPlaying() || context.IsInspectingAsset())
            return Ant::Status::Failure("finish the active edit or preview first");
        if(auto status=m_Impl->SyncExternalChanges();!status) return status;
        auto& group=m_Impl->m_Group.emplace();
        group.m_GestureSelectionRevision=context.GetSelection().Revision();
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::CommitTransformGesture(std::span<const EditorActorTransform> transforms)
    {
        if(!IsTransformGestureActive()) return Ant::Status::Failure("no interactive transform is active");
        auto& context=m_Impl->m_Context;
        if(m_Impl->m_WorldRevision!=context.GetWorld().GetMutationRevision() ||
           *m_Impl->m_Group->m_GestureSelectionRevision!=context.GetSelection().Revision())
            return Ant::Status::Failure("selection or scene changed during the gesture");
        const auto& view=context.SceneView();
        if((!view.m_Hidden.empty() || !view.m_Locked.empty()) &&
           std::ranges::any_of(transforms,[&](const auto& item){ return !view.Editable(item.m_Actor); }))
            return Ant::Status::Failure("a transform target is locked or hidden");

        // No authored mutations have occurred. Use the normal atomic batch
        // including prefab, collider, history and custom setter validation.
        m_Impl->m_Group.reset();
        context.SetTransformPreview({});
        return m_Impl->EditTransforms(transforms);
    }

    Ant::Status EditorSceneDocument::BeginTransaction()
    {
        if (IsTransactionActive())
            return Ant::Status::Failure("a document transaction is already active");
        const auto synced = m_Impl->SyncExternalChanges();
        if (!synced)
            return synced;
        const auto image = m_Impl->EnsureImage();
        if (!image)
            return image;
        m_Impl->m_Group.emplace(Impl::Group{m_Impl->m_Image, m_Impl->Selection(),
                                           m_Impl->AdditionalSelection()});
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::CommitTransaction()
    {
        if(IsTransformGestureActive())
            return Ant::Status::Failure("finish the interactive transform first");
        if (!IsTransactionActive())
            return Ant::Status::Failure("no document transaction is active");
        const auto synced = m_Impl->SyncExternalChanges();
        if (!synced)
            return synced;
        auto& group = *m_Impl->m_Group;
        if (!group.m_HasGenericEdit && !group.m_Transforms.empty())
        {
            auto change = Ant::MakeUnique<Impl::Change>();
            change->m_SelectionBefore = group.m_Selection;
            change->m_SelectionAfter = m_Impl->Selection();
            change->m_Transforms = std::move(group.m_Transforms);
            m_Impl->AppendHistory(std::move(change));
        }
        else if (group.m_HasGenericEdit)
        {
            const auto image = m_Impl->EnsureImage();
            if (!image)
                return image;
            if (m_Impl->m_Image != group.m_Start)
            {
                auto change = Ant::MakeUnique<Impl::Change>();
                Impl::MakePatch(*change, group.m_Start, m_Impl->m_Image);
                change->m_SelectionBefore = group.m_Selection;
                change->m_SelectionAfter = m_Impl->Selection();
                change->m_AdditionalBefore = group.m_AdditionalSelection;
                change->m_AdditionalAfter = m_Impl->AdditionalSelection();
                if (change->Cost() > Impl::MaxHistoryBytes)
                    return Ant::Status::Failure("transaction exceeds the undo budget");
                m_Impl->AppendHistory(std::move(change));
            }
        }
        m_Impl->m_Group.reset();
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::CancelTransaction()
    {
        if(IsTransformGestureActive())
        {
            // An unrelated world or selection change cancels only the
            // unsaved pose overlay. There is no before-image to replay.
            m_Impl->m_Context.SetTransformPreview({});
            m_Impl->m_Group.reset();
            return Ant::Status::Success();
        }
        if (!IsTransactionActive())
            return Ant::Status::Failure("no document transaction is active");
        auto& group = *m_Impl->m_Group;
        std::vector<Ant::Scene::ActorHandle> selectionHandles;
        selectionHandles.reserve(group.m_AdditionalSelection.size());
        const bool worldChanged =
            m_Impl->m_WorldRevision != m_Impl->m_Context.GetWorld().GetMutationRevision();
        if (!group.m_HasGenericEdit && !worldChanged)
        {
            if (!group.m_Transforms.empty())
            {
                const auto restored = m_Impl->ApplyTransformPatch(group.m_Transforms, false, false, true);
                if (!restored)
                    return restored;
            }
            m_Impl->m_Image.swap(group.m_Start);
            m_Impl->m_ImageDigest = AtomicFileWriter::ComputeFingerprint(m_Impl->m_Image);
            m_Impl->m_ImageInvalid = false;
        }
        else if (m_Impl->m_ImageInvalid || m_Impl->m_Image != group.m_Start || worldChanged)
        {
            auto original =
                ParseMigrateValidateSceneDocument(SceneBytes(group.m_Start), m_Impl->Services());
            if (!original)
                return Ant::Status::Failure(DescribeSceneFailure(original.GetError()));
            auto snapshot = original.GetValue().GetDocumentSnapshot();
            const auto restored =
                m_Impl->ApplyToWorld(std::move(original.GetValue()), group.m_Start, {});
            if (!restored)
                return restored;
            m_Impl->AcceptImage(group.m_Start, std::move(snapshot));
        }
        m_Impl->RestoreSelection(group.m_Selection, group.m_AdditionalSelection, std::move(selectionHandles));
        m_Impl->m_Group.reset();
        return Ant::Status::Success();
    }

    Ant::Status EditorSceneDocument::CreateActor(std::string label)
    {
        return m_Impl->Apply([&](auto& doc, auto& selection) {
            return SceneEdits::AddActor(doc, m_Impl->Services(), std::move(label), nullptr,
                                        selection);
        },{},std::nullopt,nullptr,Impl::EditTarget::AppendActors);
    }

    Ant::Status EditorSceneDocument::CreateComponentActor(std::string label, std::string_view component,
                                                        const Ant::Math::Transform& transform)
    {
        return PlaceActor(std::move(label),transform,nullptr,component);
    }

    Ant::Status EditorSceneDocument::PlaceAssembly(std::string label,const Ant::Math::Transform& transform,
        const Ant::Asset::AssetReference& mesh,std::span<const Ant::Math::Transform> parts,bool collision,
        const Ant::Asset::AssetReference& material)
    {
        if(parts.empty() || !mesh.IsValid() || m_Impl->m_Context.IsPlaying())
            return Ant::Status::Failure("Select a valid mesh and finish Play before placement");
        return m_Impl->Apply([&](auto& doc,auto& selection){
            using Value=Ant::Reflection::PropertyValue;
            const auto services=m_Impl->Services();
            if(auto s=SceneEdits::AddActor(doc,services,std::move(label),nullptr,selection);!s) return s;
            auto& actor=doc.m_Actors.back();
            const auto setPose=[&](SceneObjectId id,const auto& pose){
                return SceneEdits::WriteProperty(doc,services,id,"RelativeTransform",Value::FromTransform(pose));
            };
            if(auto s=setPose(actor.m_RootComponentId,transform);!s) return s;
            for(const auto& pose:parts)
            {
                if(auto s=SceneEdits::AddComponent(doc,services,selection,"StaticMeshComponent");!s) return s;
                const auto id=actor.m_Components.back().m_Id;
                if(auto s=SceneEdits::WriteProperty(doc,services,id,"StaticMesh",
                    Value::FromAssetReference(mesh.ToSerializedString()));!s) return s;
                if(material.IsValid())
                    if(auto s=SceneEdits::WriteProperty(doc,services,id,"Material",
                        Value::FromAssetReference(material.ToSerializedString()));!s) return s;
                if(auto s=setPose(id,pose);!s) return s;
                if(collision)
                {
                    if(auto s=SceneEdits::AddComponent(doc,services,selection,"BoxColliderComponent");!s) return s;
                    if(auto s=setPose(actor.m_Components.back().m_Id,pose);!s) return s;
                }
            }
            return Ant::Status::Success();
        },{},std::nullopt,nullptr,Impl::EditTarget::AppendActors);
    }

    Ant::Status EditorSceneDocument::PlaceActor(std::string label,const Ant::Math::Transform& transform,
        const Ant::Asset::AssetReference* mesh,std::string_view component,bool collision)
    {
        if(m_Impl->m_Context.IsPlaying()) return Ant::Status::Failure("Stop Play before placing an actor");
        return m_Impl->Apply([&](auto& doc,auto& selection) {
            const auto services=m_Impl->Services();
            if(auto add=SceneEdits::AddActor(doc,services,std::move(label),mesh,selection);!add) return add;
            if(!component.empty())
                if(auto add=SceneEdits::AddComponent(doc,services,selection,component);!add) return add;
            if(component=="RigidBodyComponent" && collision)
                if(auto s=SceneEdits::WriteProperty(doc,services,doc.m_Actors.back().m_Components.back().m_Id,
                    "Motion",Ant::Reflection::PropertyValue::FromInt64(2));!s) return s;
            if(collision)
                if(auto add=SceneEdits::AddComponent(doc,services,selection,"BoxColliderComponent");!add) return add;
            return SceneEdits::WriteProperty(doc,services,doc.m_Actors.back().m_RootComponentId,
                "RelativeTransform",Ant::Reflection::PropertyValue::FromTransform(transform));
        },{},std::nullopt,nullptr,Impl::EditTarget::AppendActors);
    }

    Ant::Status EditorSceneDocument::CreateMeshActor(const Ant::Asset::AssetReference& mesh)
    {
        return m_Impl->Apply([&](auto& doc, auto& selection) {
            const auto label = fs::path(mesh.GetAssetPath().GetRelativePath()).stem().string();
            return SceneEdits::AddActor(doc, m_Impl->Services(),
                                        label.empty() ? "Static Mesh" : label, &mesh, selection);
        },{},std::nullopt,nullptr,Impl::EditTarget::AppendActors);
    }

    Ant::Status EditorSceneDocument::DeleteActor(SceneObjectId id)
    {
        m_Impl->m_Timing = {};
        if (auto fast = m_Impl->TryDeletePrefab(id))
            return *fast;
        return m_Impl->Apply([&](auto& doc, auto& selection) {
            return SceneEdits::Remove(doc, m_Impl->Services(), id, true, selection);
        });
    }

    Ant::Status EditorSceneDocument::DeleteActors(std::span<const SceneObjectId> ids)
    {
        if(ids.empty()) return Ant::Status::Failure("Select actors to delete");
        if(ids.size()==1) return DeleteActor(ids.front());
        const std::vector<SceneObjectId> empty;
        return m_Impl->Apply([&](auto& scene,auto& primary) {
            for(const auto id:ids)
                if(auto result=SceneEdits::Remove(scene,m_Impl->Services(),id,true,primary); !result) return result;
            return Ant::Status::Success();
        },{},std::nullopt,&empty);
    }

    Ant::Status EditorSceneDocument::DuplicateActor(SceneObjectId id)
    {
        return DuplicateActors(std::span{&id, 1});
    }

    Ant::Status EditorSceneDocument::DuplicateActors(std::span<const SceneObjectId> ids,
                                                     std::vector<SceneObjectId>* copies)
    {
        std::vector<SceneObjectId> duplicates;
        const auto applied = m_Impl->Apply([&](auto& doc, auto& selection) {
            const auto duplicated = SceneEdits::DuplicateActors(doc, ids, duplicates);
            if (duplicated)
                selection = duplicates.back();
            return duplicated;
        }, {}, std::nullopt, &duplicates);
        if (applied && copies)
            *copies = std::move(duplicates);
        return applied;
    }

    Ant::Status EditorSceneDocument::RenameActor(SceneObjectId id, std::string label)
    {
        if (label.empty())
            return Ant::Status::Failure("Actor label is empty");
        if (!m_Impl->m_Context.GetWorld().GetSceneObjectRegistry().ResolveActor(id).IsResolved())
            return Ant::Status::Failure("Actor to rename was not found");
        return SetProperty(id, "DebugLabel", Ant::Reflection::PropertyValue::FromString(label));
    }

    Ant::Status EditorSceneDocument::SetTransform(SceneObjectId id,
                                                  const Ant::Math::Transform& transform)
    {
        const EditorActorTransform edit{id, transform};
        return m_Impl->EditTransforms(std::span{&edit, 1});
    }

    Ant::Status EditorSceneDocument::SetProperty(SceneObjectId id, std::string_view name,
                                                 const Ant::Reflection::PropertyValue& value)
    {
        if (name == "RelativeTransform" && value.GetType() == Ant::Reflection::PropertyValueType::Transform &&
            m_Impl->m_Context.GetWorld().GetSceneObjectRegistry().ResolveComponent(id).IsResolved())
        {
            const EditorActorTransform edit{id, value.AsTransform()};
            return m_Impl->EditTransforms(std::span{&edit, 1}, true);
        }
        return m_Impl->Apply(
            [&](auto& doc, auto&) {
                bool changed = false;
                const auto written = SceneEdits::WriteProperty(doc, m_Impl->Services(), id, name, value, &changed);
                return written && changed ? m_Impl->TrackPrefabProperty(doc, id, name) : written;
            },
            {id, std::string(name)});
    }

    Ant::Status EditorSceneDocument::WriteLightValues(std::span<const EditorLightRow> rows)
    {
        using Value=Ant::Reflection::PropertyValue;
        return m_Impl->Apply([&](auto& doc,auto&){
            for(const auto& row:rows)
            {
                if(!row.Changed()) continue;
                const auto set=[&](std::string_view name,const Value& value) {
                    bool changed=false;
                    const auto written=SceneEdits::WriteProperty(doc,m_Impl->Services(),row.m_Component,name,value,&changed);
                    return written && changed ? m_Impl->TrackPrefabProperty(doc,row.m_Component,name) : written;
                };
                const auto& draft=row.m_Draft;
                if(row.m_Source.m_Intensity!=draft.m_Intensity)
                    if(auto result=set("Intensity",Value::FromFloat(draft.m_Intensity));!result) return result;
                if(!row.m_Source.m_Color.IsNearlyEqual(draft.m_Color,0.f))
                    if(auto result=set(row.m_Type==EditorLightType::Sky?"SkyColor":"Color",
                        Value::FromLinearColor(draft.m_Color));!result) return result;
                if(row.Local() && row.m_Source.m_Range!=draft.m_Range)
                    if(auto result=set("Range",Value::FromFloat(draft.m_Range));!result) return result;
            }
            return Ant::Status::Success();
        },{},std::nullopt,nullptr,Impl::EditTarget::World,"Apply light mix");
    }

    Ant::Status EditorSceneDocument::SetCommonProperty(std::span<const SceneObjectId> components,
                                                       std::string_view name,
                                                       const Ant::Reflection::PropertyValue& value)
    {
        const auto selection=GetSelectedActorIds();
        const auto& context=m_Impl->m_Context;
        if (!context.CanEditSelection() || selection.size()<2 || selection.size()!=components.size() ||
            name=="RelativeTransform")
            return Ant::Status::Failure("Select editable actors with one matching component each");

        std::unordered_set<SceneObjectId> owners(selection.begin(),selection.end());
        const auto& objects=context.GetWorld().GetSceneObjectRegistry();
        std::string componentType;
        for (const auto id:components)
        {
            const auto* component=objects.ResolveComponent(id).m_Component;
            const auto* actor=component ? component->GetOwner() : nullptr;
            if (!actor || !owners.erase(actor->GetSceneObjectId()))
                return Ant::Status::Failure("The selection changed while editing");
            const auto type=Ant::Scene::GetComponentReflectionTypeName(*component);
            if (componentType.empty()) componentType=type;
            if (type.empty() || type!=componentType || type==Ant::Script::ManagedComponentTypeName ||
                Ant::Script::IsManagedFieldComponentType(type))
                return Ant::Status::Failure("Different component types cannot share this edit");
            int count=0;
            actor->ForEachComponent([&](const auto& entry){
                if (Ant::Scene::GetComponentReflectionTypeName(entry)==type) ++count;
            });
            if (count!=1) return Ant::Status::Failure("Ambiguous component in selection");
        }
        return m_Impl->WriteProperties(components,name,value,selection,
            "Set "+std::string(name)+" on "+std::to_string(components.size())+" components");
    }

    Ant::Status EditorSceneDocument::AssignMaterial(std::span<const SceneObjectId> meshes,
                                                      const Ant::Asset::AssetReference& material)
    {
        const auto& context=m_Impl->m_Context;
        if(!IsOpen() || IsTransactionActive() || context.IsPlaying() || context.IsInspectingAsset())
            return Status::Failure("Finish the current edit or play session before applying a material");
        if(meshes.empty()) return Status::Failure("Choose at least one mesh");
        const auto& assets=context.GetAssetRegistry();
        const auto* entry=material.IsPersistent()?assets.FindById(material.GetId()):assets.FindByPath(material.GetAssetPath());
        if(!material.IsValid() || !entry || entry->m_Type!=Asset::AssetType::Material ||
            (material.GetTypeHint()!=Asset::AssetType::Unknown && material.GetTypeHint()!=entry->m_Type) ||
            (material.GetAssetPath().IsValid() && material.GetAssetPath()!=entry->m_Path))
            return Status::Failure("Choose a material from the current project");
        const auto& objects=context.GetWorld().GetSceneObjectRegistry();
        std::unordered_set<SceneObjectId> seen;
        std::vector<SceneObjectId> targets;
        for(auto id:meshes)
        {
            if(!seen.insert(id).second) continue;
            const auto hit=objects.ResolveComponent(id);
            if(!hit.IsResolved() || !hit.m_Actor || !dynamic_cast<const Scene::StaticMeshComponent*>(hit.m_Component))
                return Status::Failure("A target mesh no longer exists");
            if(!context.SceneView().Editable(hit.m_Actor->GetSceneObjectId()))
                return Status::Failure("Unhide and unlock the target meshes first");
            targets.push_back(id);
        }
        const auto ref=Asset::AssetReference::FromIdAndPath(entry->m_Id,entry->m_Path,entry->m_Type);
        return m_Impl->WriteProperties(targets,"Material",Reflection::PropertyValue::FromAssetReference(
            ref.ToSerializedString()),GetSelectedActorIds(),"Apply "+entry->m_DisplayName+" to "+
            std::to_string(targets.size())+(targets.size()==1?" mesh":" meshes"));
    }

    // One draft, validation pass, publication and history entry. A failed
    // property or prefab override never leaves a partially edited selection.
    Ant::Status EditorSceneDocument::Impl::WriteProperties(std::span<const Id> components,
        std::string_view name,const Ant::Reflection::PropertyValue& value,const std::vector<Id>& selection,
        const std::string& description)
    {
        return Apply([&](auto& scene,auto&) {
            const auto services=Services();
            for(const auto id:components)
            {
                bool changed=false;
                if(auto written=SceneEdits::WriteProperty(scene,services,id,name,value,&changed);!written)
                    return written;
                if(changed)
                    if(auto tracked=TrackPrefabProperty(scene,id,name);!tracked) return tracked;
            }
            return Ant::Status::Success();
        },{},std::nullopt,&selection,EditTarget::World,description);
    }

    Ant::Status EditorSceneDocument::SetTransforms(std::span<const EditorActorTransform> transforms)
    {
        return m_Impl->EditTransforms(transforms);
    }

    Ant::Status EditorSceneDocument::AddComponent(SceneObjectId actor, std::string_view typeName)
    {
        return m_Impl->Apply([&](auto& doc, auto&) {
            return SceneEdits::AddComponent(doc, m_Impl->Services(), actor, typeName);
        });
    }

    Ant::Result<SceneObjectId, std::string> EditorSceneDocument::AddManagedComponent(
        SceneObjectId owner, std::string_view typeName)
    {
        using Result = Ant::Result<SceneObjectId, std::string>;
        using namespace Ant::Script;
        auto& context = m_Impl->m_Context;
        context.EnsureManagedComponentSchema();
        const auto* type = context.GetManagedComponentSchema().FindType(typeName);
        if (!type)
        {
            const auto& diagnostic = context.GetManagedComponentSchemaDiagnostic();
            return Result::Failure("managed type " + std::string(typeName) + " is unavailable. " + diagnostic);
        }
        const auto id = SceneObjectId::Create(Ant::Guid::NewGuid()).GetValue();
        const auto result = m_Impl->Apply([&](auto& doc, auto&) {
            auto* actor = SceneEdits::FindActor(doc, owner);
            if (!actor)
                return Ant::Status::Failure("managed component owner was not found");
            auto* prefab = FindPrefabInstance(doc, owner);
            AppendManagedComponentRecord(doc, *actor, id, type->m_Id);
            if (prefab)
                prefab->m_LocalComponents.insert(id);
            for (const auto& field : type->m_Fields)
            {
                const auto fieldId = SceneObjectId::Create(Ant::Guid::NewGuid()).GetValue();
                AppendManagedFieldRecord(doc, *actor, fieldId, id, field, field.m_Default);
                if (prefab)
                    prefab->m_LocalComponents.insert(fieldId);
            }
            return Ant::Status::Success();
        });
        return result ? Result::Success(id) : Result::Failure(result.GetError());
    }

    Ant::Status EditorSceneDocument::SetManagedField(SceneObjectId binding, std::string_view fieldName,
        const Ant::Reflection::PropertyValue& value)
    {
        using namespace Ant::Script;
        auto& context = m_Impl->m_Context;
        context.EnsureManagedComponentSchema();
        const auto component = context.InspectManagedComponent(binding);
        if (!component)
            return Ant::Status::Failure("managed component " + binding.ToString() + " was not found");
        const auto& schema = context.GetManagedComponentSchema();
        const auto* type = schema.FindType(component->m_Type);
        if (!type)
            type = schema.FindClrType(component->m_Type);
        if (!type)
            return Ant::Status::Failure("managed type " + component->m_Type + " is unavailable. " +
                context.GetManagedComponentSchemaDiagnostic());
        const auto* field = type->FindField(fieldName);
        if (!field)
            return Ant::Status::Failure("managed field " + std::string(fieldName) + " is not declared by " + type->m_Id);
        try
        {
            ValidateManagedFieldValue(field->m_Kind, value);
        }
        catch (const std::exception& error)
        {
            return Ant::Status::Failure(error.what());
        }
        const auto& objects = context.GetWorld().GetSceneObjectRegistry();
        auto storedValue = value;
        if (field->m_Kind == ManagedFieldKind::Actor)
        {
            const auto id = value.AsSceneObjectReference().m_Id;
            if (id.IsValid() && !objects.ResolveActor(id).IsResolved())
                return Ant::Status::Failure("the managed actor reference needs an actor ID from this scene");
        }
        if (field->m_Kind == ManagedFieldKind::Asset)
        {
            const auto parsed = Ant::Asset::AssetReference::Parse(value.AsAssetReference().m_Path);
            if (!parsed)
                return Ant::Status::Failure(parsed.GetError());
            const auto& reference = parsed.GetValue();
            if (reference.IsValid())
            {
                const auto& registry = context.GetAssetRegistry();
                const auto* asset = reference.IsPersistent() ? registry.FindById(reference.GetId())
                                                            : registry.FindByPath(reference.GetAssetPath());
                if (!asset)
                    return Ant::Status::Failure("the managed asset reference needs an asset from this project");
                const auto resolved = asset->m_Id.IsPersistent()
                    ? Ant::Asset::AssetReference::FromIdAndPath(asset->m_Id, asset->m_Path, asset->m_Type)
                    : reference;
                storedValue = Ant::Reflection::PropertyValue::FromAssetReference(resolved.ToSerializedString());
            }
        }
        const auto stored = std::ranges::find(component->m_Fields, fieldName, &ManagedAuthoredField::m_Field);
        if (stored != component->m_Fields.end())
        {
            if (!IsTransactionActive() && field->m_Kind != ManagedFieldKind::Actor &&
                field->m_Kind != ManagedFieldKind::Asset)
                return m_Impl->EditManagedScalar(stored->m_Id, storedValue);
            return SetProperty(stored->m_Id, "Value", storedValue);
        }

        const auto target = objects.ResolveComponent(binding);
        const auto owner = target.m_Component->GetOwner()->GetSceneObjectId();
        return m_Impl->Apply([&](auto& doc, auto&) {
            auto* actor = SceneEdits::FindActor(doc, owner);
            if (!actor || !SceneEdits::FindComponent(doc, binding))
                return Ant::Status::Failure("managed component owner was not found");
            const auto id = SceneObjectId::Create(Ant::Guid::NewGuid()).GetValue();
            AppendManagedFieldRecord(doc, *actor, id, binding, *field, storedValue);
            if (auto* prefab = FindPrefabInstance(doc, owner))
                prefab->m_LocalComponents.insert(id);
            return Ant::Status::Success();
        });
    }

    Ant::Status EditorSceneDocument::RemoveComponent(SceneObjectId id)
    {
        return m_Impl->Apply([&](auto& doc, auto& selection) {
            const auto* binding = SceneEdits::FindComponent(doc, id);
            if (binding && binding->m_TypeName == Ant::Script::ManagedComponentTypeName)
            {
                const auto* owner = SceneEdits::FindActor(doc, binding->m_OwnerId);
                std::vector<SceneObjectId> fields;
                for (const auto& entry : owner->m_Components)
                {
                    if (!Ant::Script::IsManagedFieldComponentType(entry.m_TypeName))
                        continue;
                    const auto property = std::ranges::find(entry.m_Properties, "Binding",
                        &ScenePropertyRecord::m_Name);
                    if (property != entry.m_Properties.end() &&
                        property->m_Value.AsSceneObjectReference().m_Id == id)
                        fields.push_back(entry.m_Id);
                }
                for (const auto field : fields)
                {
                    const auto removed = SceneEdits::Remove(doc, m_Impl->Services(), field, false, selection);
                    if (!removed) return removed;
                }
            }
            return SceneEdits::Remove(doc, m_Impl->Services(), id, false, selection);
        });
    }

    Ant::Status EditorSceneDocument::ReparentComponent(SceneObjectId id, SceneObjectId parent)
    {
        return m_Impl->Apply(
            [&](auto& doc, auto&) { return SceneEdits::Reparent(doc, id, parent); });
    }
} // namespace Ant::Editor
