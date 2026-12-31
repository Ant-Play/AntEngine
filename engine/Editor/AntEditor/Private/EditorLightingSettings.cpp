#include "EditorContext.h"

#include "IO/AtomicFileWriter.h"
#include "ProjectRenderSettings.h"
#include "Serialization/Json.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Ant::Editor
{
    namespace
    {
        namespace fs=std::filesystem;
        using Json::Value;

        Value Color(const Math::LinearColor& rgb)
        {
            return Value::FromArray({Value::FromFloat(rgb.R()),Value::FromFloat(rgb.G()),Value::FromFloat(rgb.B())});
        }

        Value EncodePreset(const Render::SceneLightingOptions& lighting)
        {
            auto day=lighting.m_Daylight.value_or(Render::DaylightSettings{});
            day.m_bUseSceneLights|=!lighting.m_Daylight.has_value();
            Value::Object fields{
                {"UseSceneLights",Value::FromBool(day.m_bUseSceneLights)},
                {"ExposureEV",Value::FromFloat(lighting.m_ExposureEV)},
                {"LocalLightScale",Value::FromFloat(day.m_LocalLightScale)},
                {"EmissiveScale",Value::FromFloat(day.m_EmissiveScale)},
                {"EnvironmentTint",Color(day.m_EnvironmentTint)},
                {"EnvironmentIntensity",Value::FromFloat(day.m_EnvironmentIntensity)},
                {"EnvironmentYawDegrees",Value::FromFloat(day.m_EnvironmentYawDegrees)},
                {"ReflectionLayer",Value::FromUInt64(day.m_ReflectionLayer)}
            };
            if(!day.m_bUseSceneLights)
            {
                const auto unit=day.m_ToSun.Normalized();
                fields.emplace("ToSun",Value::FromArray({
                    Value::FromDouble(unit.X()),Value::FromDouble(unit.Y()),Value::FromDouble(unit.Z())}));
                fields.emplace("SunColor",Color(day.m_SunColor));
                fields.emplace("SkyColor",Color(day.m_SkyColor));
                fields.emplace("GroundColor",Color(day.m_GroundColor));
                fields.emplace("SunIntensity",Value::FromFloat(day.m_SunIntensity));
                fields.emplace("SkyIntensity",Value::FromFloat(day.m_SkyIntensity));
            }
            return Value::FromObject(std::move(fields));
        }

        // Only fields exposed as project controls in the lighting workspace.
        void WriteQuality(Value::Object& root,const Render::SceneLightingOptions& light)
        {
            const auto flag=[&](const char* key,bool value){root.insert_or_assign(key,Value::FromBool(value));};
            const auto number=[&](const char* key,float value){root.insert_or_assign(key,Value::FromFloat(value));};
            flag("DiffuseGI",light.m_bEnableDiffuseGI);
            flag("DiffuseGISecondBounce",light.m_bEnableDiffuseGISecondBounce);
            flag("VirtualShadowMaps",light.m_bEnableVirtualShadowMaps);
            flag("AmbientOcclusion",light.m_bEnableAmbientOcclusion);
            flag("TemporalAA",light.m_bTemporalAA);
            flag("ScreenReflections",light.m_bScreenReflections);
            flag("FilmicToneCurve",light.m_bFilmicToneCurve);
            flag("PhotographicCamera",light.m_bPhotographicCamera);
            number("AmbientOcclusionStrength",light.m_AmbientOcclusionStrength);
            number("CameraBloom",light.m_CameraBloom);
            number("CameraVignette",light.m_CameraVignette);
            number("CameraExposureRangeEV",light.m_CameraExposureRangeEV);
        }

        void SetCatalog(EditorLightingPreview& target,const Render::ProjectRenderSettings& project)
        {
            target.m_Catalog=project.m_Presets;
            target.m_Presets.clear();
            for(const auto& entry:target.m_Catalog) target.m_Presets.push_back(entry.first);
            target.m_StartupPreset=project.m_ActivePreset;
            target.m_StartupLighting=project.m_Lighting;
        }
    }

    Render::ProjectRenderSettings EditorLightingPreview::LoadProject(const fs::path& root)
    {
        const auto path=root/Render::ProjectRenderConfig;
        Render::ProjectRenderSettings settings;
        std::string data;
        if(fs::exists(path))
        {
            const auto bytes=Asset::ReadAssetSourceFile(path);
            if(!bytes) throw std::runtime_error(bytes.GetError());
            data=bytes.GetValue();
            settings=Render::ParseProjectRenderSettings(data,path.string());
        }
        m_Config=path;
        m_FileContents=std::move(data);
        SetCatalog(*this,settings);
        Restore();
        m_Changed=false;
        return settings;
    }

    bool EditorLightingPreview::SelectPreset(std::string_view name)
    {
        const auto preset=m_Catalog.find(name);
        if(preset==m_Catalog.end()) return false;
        m_Preset=preset->first;
        m_Lighting.m_Daylight=preset->second;
        m_Lighting.m_ExposureEV=preset->second.m_ExposureEV;
        m_Changed=true;
        return true;
    }

    void EditorLightingPreview::Restore()
    {
        m_Lighting=m_StartupLighting;
        m_Preset=m_StartupPreset;
        m_Changed=true;
        m_Compare=false;
    }

    Ant::Status EditorLightingPreview::SavePreset(std::string name,bool makeDefault,bool replace,bool includeRendering)
    {
        if(!CanSave()) return Status::Failure("Open a project to save lighting");
        if(name.empty() || name.size()>80 || name.front()==' ' || name.back()==' ' ||
           std::any_of(name.begin(),name.end(),[](unsigned char c){return c<32 || c==127 || c=='#';}))
            return Status::Failure("Use 1 to 80 bytes without #, leading or trailing spaces, or control characters");
        if(m_Catalog.contains(name) && !replace)
            return Status::Failure("This preset already exists. Choose another name or enable replacement.");
        try
        {
            Value::Object fields;
            if(m_FileContents.empty()) fields.emplace("Version",Value::FromInt64(1));
            else
            {
                const auto original=Json::Parse(m_FileContents,m_Config.string());
                if(!original) return Status::Failure("Cannot read project lighting settings");
                fields=original.GetValue().GetObject();
            }
            Value::Object presets;
            if(const auto it=fields.find("LightingPresets");it!=fields.end()) presets=it->second.GetObject();
            presets.insert_or_assign(name,EncodePreset(m_Lighting));
            fields.insert_or_assign("LightingPresets",Value::FromObject(std::move(presets)));
            if(makeDefault) fields.insert_or_assign("DefaultPreset",Value::FromString(name));
            if(includeRendering) WriteQuality(fields,m_Lighting);

            // Round-trip through the same validator used by the player before touching the file.
            auto data=Json::Write(Value::FromObject(std::move(fields)),true);
            const auto validated=Render::ParseProjectRenderSettings(data,m_Config.string());
            using namespace IO;
            fs::create_directories(m_Config.parent_path());
            auto write=AtomicFileWriter::Prepare({.m_TargetPath=m_Config,.m_Content=data,
                .m_Operation=m_FileContents.empty()?AtomicFileOperation::InstallIfAbsent:AtomicFileOperation::ReplaceExisting});
            if(!write) return Status::Failure("Cannot save lighting: "+write.GetError().m_Reason);
            if(!m_FileContents.empty() && write.GetValue().GetEvidence().m_Baseline.m_Content.ToHexString()!=
               AtomicFileWriter::ComputeFingerprint(m_FileContents).ToHexString())
                return Status::Failure("Rendering.json changed outside this editor. Reopen the project first.");
            const auto saved=AtomicFileWriter::Commit(std::move(write.GetValue()));
            if(!saved.m_Result.IsCommitted()) return Status::Failure(saved.m_Result.m_Reason);
            m_FileContents=std::move(data);
            SetCatalog(*this,validated);
            (void)SelectPreset(name);
            return Status::Success();
        }
        catch(const std::exception& error)
        {
            return Status::Failure(std::string("Cannot save lighting: ")+error.what());
        }
    }
}
