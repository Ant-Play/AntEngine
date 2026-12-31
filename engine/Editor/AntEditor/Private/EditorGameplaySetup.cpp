#include "EditorGameplaySetup.h"

#include "Actor.h"
#include "CameraComponent.h"
#include "EditorContext.h"
#include "GameBuild.h"
#include "GameplaySession.h"
#include "IO/AtomicFileWriter.h"
#include "Serialization/Json.h"

#include <algorithm>
#include <cmath>

namespace Ant::Editor
{
    namespace
    {
        using Json::Value;
        bool Matches(const Value& entry,const std::string& key)
        {
            const auto id=Asset::AssetId::Parse(entry.GetObject().at("id").GetString());
            return id && id.GetValue().ToString()==key;
        }
    }

    void EditorGameplaySetup::LoadPresentation(const EditorContext& editor)
    {
        using Json::ValueType;
        const auto& project=editor.GetProjectContext();
        const auto profile=GameBuild::CookProfile::Load(project.GetProjectFile());
        const auto source=profile.FindFileSource(project.GetProjectRoot(),"Game/presentation.json");
        if(!source) return;
        m_HudPath=*source;
        const auto bytes=Asset::ReadAssetSourceFile(*source);
        if(!bytes) throw std::runtime_error(bytes.GetError());
        m_HudSource=bytes.GetValue();
        const auto data=Json::Parse(m_HudSource,"Game/presentation.json");
        if(!data || data.GetValue().GetType()!=ValueType::Object)
            throw std::runtime_error("Invalid presentation file");
        auto root=data.GetValue().GetObject();
        const auto version=root.at("version").ReadInt();
        if(!version || version.GetValue()!=1 || root.at("zones").GetType()!=ValueType::Array)
            throw std::runtime_error("Invalid presentation version or zones");
        auto zones=root.at("zones").GetArray();
        std::string objective;
        bool exists=false;
        for(const auto& zone:zones)
        {
            if(zone.GetType()!=ValueType::Object) throw std::runtime_error("Invalid HUD zone");
            const auto& row=zone.GetObject();
            for(const auto field:{"scene","title","objective"})
                if(row.at(field).GetType()!=ValueType::String) throw std::runtime_error("Invalid HUD text");
            const auto& scene=row.at("scene").GetString();
            if(scene==m_Key) exists=true;
            if(scene==m_Seed) objective=row.at("objective").GetString();
        }
        if(exists) return;
        const auto label=editor.GetDocument().GetPath().stem().u8string();
        zones.push_back(Value::FromObject({{"scene",Value::FromString(m_Key)},
            {"title",Value::FromString(std::string(label.begin(),label.end()))},
            {"objective",Value::FromString(objective)}}));
        root.insert_or_assign("zones",Value::FromArray(std::move(zones)));
        m_HudNext=Json::Write(Value::FromObject(std::move(root)),true);
        m_Editable&=Project::IsPathInsideDirectory(Project::NormalizeProjectPath(*source),project.GetProjectRoot());
    }

    Status EditorGameplaySetup::Load(const EditorContext& editor)
    {
        *this={};
        const auto& document=editor.GetDocument();
        if(!document.IsOpen()) return Status::Failure("Open a level to configure gameplay");
        try
        {
            const auto path=editor.GetGameplayConfigurationPath();
            if(path.empty() || !std::filesystem::exists(path)) return Status::Success();
            const auto bytes=Asset::ReadAssetSourceFile(path);
            if(!bytes) return Status::Failure(bytes.GetError());
            const auto config=Game::ReadGameplayControls(bytes.GetValue());
            const auto parsed=Json::Parse(bytes.GetValue(),"gameplay definition");
            if(!parsed || config.m_Levels.empty()) return Status::Failure("Invalid gameplay settings");
            const auto& levels=config.m_Levels;
            m_Key=editor.GetGameplaySceneKey();
            auto found=std::ranges::find(levels,m_Key,&Game::LevelControls::m_Scene);
            m_Found=found!=levels.end();
            if(!m_Found)
            {
                // Reuse movement tuning only. An actor ID from a different scene must never be guessed.
                const auto& startup=editor.GetProjectContext().GetDescriptor().m_StartupScene;
                const auto* asset=startup.IsValid()?editor.GetAssetRegistry().FindByPath(startup.GetAssetPath()):nullptr;
                if(asset) found=std::ranges::find(levels,asset->m_Id.ToString(),&Game::LevelControls::m_Scene);
                if(found==levels.end()) found=levels.begin();
                m_Seed=found->m_Scene;
            }
            else
            {
                m_Player=found->m_Player;
                m_Camera=found->m_Camera;
            }
            m_Walk=found->m_WalkSpeed;
            m_Sprint=found->m_SprintSpeed;
            m_Jump=found->m_JumpSpeed;
            m_Arm=found->m_CameraDistance;
            m_Shoulder=found->m_Shoulder;
            m_SaveSlot=config.m_SaveSlot;
            m_Path=path;
            m_Bytes=bytes.GetValue();
            m_Editable=parsed.GetValue().GetObject().at("version").ReadInt().GetValue()==2 &&
                Project::IsPathInsideDirectory(Project::NormalizeProjectPath(path),editor.GetProjectContext().GetProjectRoot());
            LoadPresentation(editor);
            return Status::Success();
        }
        catch(const std::exception& error)
        {
            *this={};
            return Status::Failure(std::string("Cannot read gameplay settings: ")+error.what());
        }
    }

    Status EditorGameplaySetup::Validate(const EditorContext& context) const
    {
        if(!HasGameplay()) return Status::Failure("This project has no gameplay configuration");
        if(!context.GetDocument().IsOpen() || context.GetDocument().GetPath().empty() || context.GetDocument().IsDirty())
            return Status::Failure("Save the current level first");
        if(context.IsPlaying() || context.GetDocument().IsTransactionActive() || context.IsInspectingAsset())
            return Status::Failure("Finish the current edit or play session first");
        const auto& objects=context.GetWorld().GetSceneObjectRegistry();
        const auto* player=objects.ResolveActor(m_Player).m_Actor;
        const auto* camera=objects.ResolveActor(m_Camera).m_Actor;
        if(!player || !player->GetRootComponent()) return Status::Failure("Choose an actor with a root component");
        if(!camera || !camera->GetRootComponent() || !camera->GetComponent<Scene::CameraComponent>())
            return Status::Failure("Choose a camera actor in this level");
        if(m_Player==m_Camera) return Status::Failure("The player and camera must be different actors");
        if(!(m_Walk>=.1 && m_Walk<=30 && m_Sprint>=m_Walk && m_Sprint<=50 && m_Jump>=0 && m_Jump<=20 &&
             m_Arm>=0 && m_Arm<=25 && m_Shoulder>=-2 && m_Shoulder<=2))
            return Status::Failure("Check speed and camera limits. Sprint speed cannot be less than walk speed.");
        return Status::Success();
    }

    Status EditorGameplaySetup::Save(const EditorContext& context)
    {
        if(!CanWrite()) return Status::Failure("Only project-local gameplay v2 files can be edited here");
        if(auto valid=Validate(context);!valid) return valid;
        try
        {
            using namespace IO;
            const auto& doc=context.GetDocument();
            if(context.GetGameplayConfigurationPath()!=m_Path || context.GetGameplaySceneKey()!=m_Key)
                return Status::Failure("The active level or profile changed. Reopen player settings.");
            const auto scene=Asset::ReadAssetSourceFile(doc.GetPath());
            if(!scene || AtomicFileWriter::ComputeFingerprint(scene.GetValue()).ToHexString()!=doc.GetOpenedDiskFingerprint())
                return Status::Failure("The saved level changed. Reopen it before editing player settings.");
            const auto original=Json::Parse(m_Bytes,"gameplay definition");
            if(!original) return Status::Failure("Invalid gameplay settings");
            auto root=original.GetValue().GetObject();
            auto levels=root.at("scenes").GetArray();
            auto source=std::ranges::find_if(levels,[&](const auto& entry){return Matches(entry,m_Found?m_Key:m_Seed);});
            if(source==levels.end()) return Status::Failure("The source configuration no longer exists");
            auto fields=source->GetObject();
            if(!m_Found)
            {
                // Copy only well-defined movement and camera data, never project-specific references.
                const std::string_view tuning[]={"eyeHeight","turnToMovement","acceleration","radius","height",
                    "stepHeight","interactionDistance","yaw","pitch"};
                std::erase_if(fields,[&](const auto& field){return std::ranges::find(tuning,field.first)==std::end(tuning);});
                // An implicit save slot derives from the first scene ID. Keep that identity on insert.
                root.try_emplace("saveSlot",Value::FromString(m_SaveSlot));
            }
            fields.erase("speed");
            fields.insert_or_assign("id",Value::FromString(m_Key));
            fields.insert_or_assign("player",Value::FromString(m_Player.ToString()));
            fields.insert_or_assign("camera",Value::FromString(m_Camera.ToString()));
            fields.insert_or_assign("walkSpeed",Value::FromDouble(m_Walk));
            fields.insert_or_assign("sprintSpeed",Value::FromDouble(m_Sprint));
            fields.insert_or_assign("jumpSpeed",Value::FromDouble(m_Jump));
            fields.insert_or_assign("cameraDistance",Value::FromDouble(m_Arm));
            fields.insert_or_assign("cameraShoulder",Value::FromDouble(m_Shoulder));
            if(m_Found) *source=Value::FromObject(std::move(fields));
            else levels.push_back(Value::FromObject(std::move(fields)));
            root.insert_or_assign("scenes",Value::FromArray(std::move(levels)));
            auto data=Json::Write(Value::FromObject(std::move(root)),true);
            (void)Game::ReadGameplayControls(data);
            auto write=AtomicFileWriter::Prepare({.m_TargetPath=m_Path,.m_Content=data,
                                                  .m_Operation=AtomicFileOperation::ReplaceExisting});
            if(!write) return Status::Failure(write.GetError().m_Reason);
            if(write.GetValue().GetEvidence().m_Baseline.m_Content!=AtomicFileWriter::ComputeFingerprint(m_Bytes))
                return Status::Failure("Gameplay settings changed outside this editor. Reopen the panel first.");
            // A newly playable level also needs a HUD zone when the cook profile includes one.
            // Install the additive HUD entry before enabling gameplay. On a known gameplay failure
            // restore it only if the file still contains our exact bytes.
            if(NeedsHudEntry())
            {
                const auto& project=context.GetProjectContext();
                auto file=GameBuild::CookProfile::Load(project.GetProjectFile()).FindFileSource(
                    project.GetProjectRoot(),"Game/presentation.json");
                if(!file || *file!=m_HudPath) return Status::Failure("The presentation profile changed");
                auto hud=AtomicFileWriter::Prepare({.m_TargetPath=m_HudPath,.m_Content=m_HudNext,
                                                    .m_Operation=AtomicFileOperation::ReplaceExisting});
                if(!hud) return Status::Failure(hud.GetError().m_Reason);
                if(hud.GetValue().GetEvidence().m_Baseline.m_Content!=AtomicFileWriter::ComputeFingerprint(m_HudSource))
                    return Status::Failure("Presentation settings changed outside this editor. Reopen the panel first.");
                const auto saved=AtomicFileWriter::Commit(std::move(hud.GetValue()));
                if(!saved.m_Result.IsCommitted()) return Status::Failure(saved.m_Result.m_Reason);
            }
            auto result=AtomicFileWriter::Commit(std::move(write.GetValue()));
            if(!result.m_Result.IsCommitted())
            {
                if(!NeedsHudEntry()) return Status::Failure(result.m_Result.m_Reason);
                if(result.m_Result.m_Outcome==AtomicFileOutcome::Indeterminate)
                    return Status::Failure("The HUD was updated but the gameplay save outcome is unknown. Reopen the project.");
                auto revert=AtomicFileWriter::Prepare({.m_TargetPath=m_HudPath,.m_Content=m_HudSource,
                                                       .m_Operation=AtomicFileOperation::ReplaceExisting});
                if(!revert || revert.GetValue().GetEvidence().m_Baseline.m_Content!=AtomicFileWriter::ComputeFingerprint(m_HudNext) ||
                   !AtomicFileWriter::Commit(std::move(revert.GetValue())).m_Result.IsCommitted())
                    return Status::Failure("The gameplay save failed and the new HUD zone could not be reverted. Check presentation.json.");
                return Status::Failure(result.m_Result.m_Reason);
            }
            if(NeedsHudEntry()) {m_HudSource=std::move(m_HudNext);m_HudNext.clear();}
            m_Bytes=std::move(data);
            m_Found=true;
            return Status::Success();
        }
        catch(const std::exception& error)
        {
            return Status::Failure(std::string("Cannot save gameplay: ")+error.what());
        }
    }
}
