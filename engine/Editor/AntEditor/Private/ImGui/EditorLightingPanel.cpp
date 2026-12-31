#include "EditorImGuiPanels.h"

#if defined(_WIN32)
#include "Actor.h"
#include "DebugUIPanel.h"
#include "DirectionalLightComponent.h"
#include "EditorContext.h"
#include "EditorSceneDialogs.h"
#include "EditorUI.h"
#include "EditorImGuiTrace.h"
#include "SceneRenderer.h"
#include "SkyLightComponent.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <imgui.h>

namespace Ant::Editor
{
    namespace
    {
        using namespace UI;
        using Render::DaylightSettings;
        constexpr float Pi=std::numbers::pi_v<float>;

        DaylightSettings GetDay(const EditorLightingPreview& preview)
        {
            auto day=preview.m_Lighting.m_Daylight.value_or(DaylightSettings{});
            if(!preview.m_Lighting.m_Daylight) day.m_bUseSceneLights=true;
            day.m_ExposureEV=preview.m_Lighting.m_ExposureEV;
            return day;
        }

        void CopySceneRig(EditorContext& editor,DaylightSettings& day)
        {
            day.m_ToSun=Math::Vector3(.5,.5,.707).Normalized();
            day.m_SunColor={1,.93f,.8f,1};
            day.m_SkyColor={.5f,.66f,.95f,1};
            day.m_GroundColor={.32f,.3f,.28f,1};
            bool sun=false,sky=false;
            editor.GetWorld().ForEachActor([&](const Scene::Actor& actor){
                if(!sun)
                    if(const auto* key=actor.GetComponent<Scene::DirectionalLightComponent>())
                    {
                        day.m_ToSun=key->GetDirection();
                        day.m_SunColor=key->GetLightColor();
                        day.m_SunIntensity=key->GetIntensity();
                        sun=true;
                    }
                if(!sky)
                    if(const auto* fill=actor.GetComponent<Scene::SkyLightComponent>())
                    {
                        const auto& settings=fill->GetLightingSettings();
                        day.m_SkyColor=settings.m_SkyColor;
                        day.m_GroundColor=settings.m_GroundColor;
                        day.m_SkyIntensity=settings.m_Intensity;
                        sky=true;
                    }
            });
        }

        void FieldLabel(const char* label)
        {
            const float left=ImGui::GetCursorPosX();
            const float labelWidth=std::min(128.f,ImGui::GetContentRegionAvail().x*.41f);
            ImGui::AlignTextToFramePadding();
            ImGui::TextDisabled("%s",label);
            ImGui::SameLine(left+labelWidth);
            ImGui::SetNextItemWidth(-1);
        }

        bool Scalar(const char* label,float& value,float minimum,float maximum,const char* format="%.2f")
        {
            FieldLabel(label);
            ImGui::PushID(label);
            const bool changed=ValueSlider("##value",&value,minimum,maximum,format,ImGuiSliderFlags_AlwaysClamp);
            ImGui::SetItemTooltip("Drag to adjust or Ctrl+click to enter a number");
            ImGui::PopID();
            return changed;
        }

        bool Rgb(const char* label,Math::LinearColor& value)
        {
            float rgb[]={value.R(),value.G(),value.B()};
            FieldLabel(label);
            ImGui::PushID(label);
            const bool changed=ImGui::ColorEdit3("##color",rgb,ImGuiColorEditFlags_Float|ImGuiColorEditFlags_HDR);
            if(changed)
                value={std::clamp(rgb[0],0.f,64.f),std::clamp(rgb[1],0.f,64.f),std::clamp(rgb[2],0.f,64.f),1.f};
            ImGui::PopID();
            return changed;
        }

        // Polar plot: radial distance is angular distance from the zenith, with +X at the top.
        bool SunControl(DaylightSettings& day)
        {
            float az=std::atan2(float(day.m_ToSun.Y()),float(day.m_ToSun.X()))*180/Pi;
            float el=std::asin(std::clamp(float(day.m_ToSun.Z()),-1.f,1.f))*180/Pi;
            if(az<0) az+=360.f;
            bool changed=false;
            const auto p=ImGui::GetCursorScreenPos();
            const float w=ImGui::GetContentRegionAvail().x;
            const bool plot=w>=265;
            if(plot)
            {
                const ImVec2 c(p.x+47,p.y+44);
                constexpr float r=35;
                ImGui::InvisibleButton("##sun dome",{94,88});
                auto& d=*ImGui::GetWindowDrawList();
                if(ImGui::IsItemHovered())
                {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    ImGui::SetTooltip("Drag the sun. Centre is overhead, rim is the horizon.");
                }
                if(ImGui::IsItemActive() && ImGui::IsMouseDown(0))
                {
                    const auto mouse=ImGui::GetMousePos();
                    const float x=mouse.x-c.x,y=mouse.y-c.y;
                    if(x*x+y*y>1) az=std::fmod(std::atan2(x,-y)*180/Pi+360.f,360.f);
                    el=std::clamp(90.f-std::sqrt(x*x+y*y)/r*90.f,0.f,89.99f);
                    changed=true;
                }
                d.AddCircleFilled(c,r,IM_COL32(20,32,48,255),48);
                d.AddCircle(c,r,ImGui::IsItemActive()?Blue:IM_COL32(80,108,138,255),48,1.5f);
                d.AddCircle(c,r*.5f,IM_COL32(65,84,106,255),32);
                for(int i=0;i<24;++i)
                {
                    const float a=float(i)*Pi/12.f,x=std::sin(a),y=-std::cos(a);
                    const float len=(i%6==0)?6.f:2.f;
                    d.AddLine({c.x+x*r,c.y+y*r},{c.x+x*(r-len),c.y+y*(r-len)},Muted);
                }
                const float l=r*std::clamp(1.f-el/90.f,0.f,1.f),angle=az*Pi/180;
                const ImVec2 sun(c.x+l*std::sin(angle),c.y-l*std::cos(angle));
                d.AddLine(c,sun,Amber,1.5f);
                d.AddCircleFilled(sun,11,IM_COL32(255,189,76,48),32);
                d.AddCircleFilled(sun,5.5f,el>=0?IM_COL32(255,210,128,255):Muted,24);
                ImGui::SameLine();
            }
            ImGui::BeginGroup();
            const auto drag=[&](const char* id,const char* name,float& v,float low,float high)
            {
                ImGui::SetNextItemWidth(-1);
                return ImGui::DragFloat(id,&v,.25f,low,high,name,ImGuiSliderFlags_AlwaysClamp);
            };
            changed|=drag("##az","Azimuth    %.1f deg",az,0,360);
            changed|=drag("##el","Elevation    %.1f deg",el,-90,90);
            ImGui::SetNextItemWidth(-1);
            changed|=ImGui::DragFloat("##power",&day.m_SunIntensity,.05f,0,100000,"Sun strength    %.2f",ImGuiSliderFlags_AlwaysClamp);
            ImGui::EndGroup();
            if(changed)
            {
                const float a=az*Pi/180,b=el*Pi/180;
                day.m_ToSun={std::cos(a)*std::cos(b),std::sin(a)*std::cos(b),std::sin(b)};
            }
            return changed;
        }

        void SaveDialog(EditorLightingPreview& preview,EditorSceneDialogs& dialogs)
        {
            auto& save=dialogs.m_LightingSave;
            ImGui::SetNextWindowSize({430,0},ImGuiCond_Appearing);
            ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(),ImGuiCond_Appearing,{.5f,.5f});
            if(!ImGui::BeginPopupModal("Save lighting preset",nullptr,
                       ImGuiWindowFlags_NoResize|ImGuiWindowFlags_AlwaysAutoResize)) return;
            ImGui::TextDisabled("Project   /   Config   /   Rendering.json");
            if(ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(-1);
            if(ImGui::InputTextWithHint("##name","Preset name",save.m_Name.data(),save.m_Name.size(),
                                        ImGuiInputTextFlags_AutoSelectAll))
            {
                save.m_Reason.clear();
                save.m_Replace=false;
            }
            const bool exists=preview.m_Catalog.contains(save.m_Name.data());
            if(exists) ImGui::Checkbox("Replace this preset",&save.m_Replace);
            if(save.m_Name[0] && save.m_Name.data()==preview.m_StartupPreset)
                ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(Amber),"This is the project default.");
            else ImGui::Checkbox("Use as project default",&save.m_Default);
            ImGui::Checkbox("Also apply camera and quality to all presets",&save.m_Quality);
            ImGui::TextWrapped("The preset stores sun and sky, exposure, local lights, emission and environment.");
            if(!save.m_Reason.empty())
            {
                ImGui::PushStyleColor(ImGuiCol_Text,Red);
                ImGui::TextWrapped("%s",save.m_Reason.c_str());
                ImGui::PopStyleColor();
            }
            ImGui::Separator();
            ImGui::BeginDisabled(!save.m_Name[0] || (exists && !save.m_Replace));
            if(Tool("save-pres",Glyph::Save,"Save preset","Write project lighting",Fill::Primary,122,30))
            {
                const auto result=preview.SavePreset(save.m_Name.data(),save.m_Default,save.m_Replace,save.m_Quality);
                if(result)
                {
                    dialogs.m_Notification="Saved lighting preset "+preview.m_Preset;
                    ImGui::CloseCurrentPopup();
                }
                else save.m_Reason=result.GetError();
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if(ImGui::Button("Cancel",{90,30}) || ImGui::IsKeyPressed(ImGuiKey_Escape,false)) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }

    void DrawLightingMixer(EditorContext& context,EditorSceneDialogs& dialogs)
    {
        if(ImGui::Begin("Scene Hierarchy"))
        {
            using namespace UI;
            PaneHeading(Glyph::Sun,"Lighting","Preview");
            auto& preview=context.GetLightingPreview();
            const float width=ImGui::GetContentRegionAvail().x;
            const float tab=std::max(68.f,std::floor((width-29-2*ImGui::GetStyle().ItemSpacing.x)*.5f));
            if(Action("environment",Glyph::Sky,width<282?"Looks":"Environment",
                "Preview the sky, sun and post-processing",!dialogs.m_ShowLights?Ink:Caption,
                !dialogs.m_ShowLights?Fill::Active:Fill::Quiet,tab,false,26)) dialogs.m_ShowLights=false;
            ImGui::SameLine();
            if(Action("lights",Glyph::Bulb,width<282?"Lights":"Scene lights",
                "Preview the authored rig. Blend and solo individual lights.",dialogs.m_ShowLights?Ink:Caption,
                dialogs.m_ShowLights?Fill::Active:Fill::Quiet,tab,false,26)) dialogs.m_ShowLights=true;
            ImGuiTrace::TraceLastItem("Lights","Page","Rig");
            ImGui::SameLine();
            if(Tool("back",Glyph::Close,nullptr,"Return to the outliner and details",Fill::Quiet,27,25)) dialogs.ToggleLighting();
            if(dialogs.m_ShowLights)
            {
                DrawSceneLights(context,dialogs);
                ImGui::End();
                return;
            }
            ImGui::SetNextItemWidth(std::max(50.f,width-72));
            if(ImGui::BeginCombo("##lighting",preview.m_Preset.empty()?"Scene lights":preview.m_Preset.c_str()))
            {
                if(preview.m_Presets.empty()) ImGui::TextDisabled("No saved presets");
                for(const auto& name:preview.m_Presets)
                    if(ImGui::Selectable(name.c_str(),name==preview.m_Preset)) (void)preview.SelectPreset(name);
                ImGui::EndCombo();
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(!preview.CanSave() || context.IsPlaying());
            if(Tool("store",Glyph::Save,nullptr,"Save a project lighting preset",Fill::Primary,29,25))
            {
                auto& save=dialogs.m_LightingSave;
                save={};
                if(preview.m_Preset.size()<save.m_Name.size())
                    std::copy(preview.m_Preset.begin(),preview.m_Preset.end(),save.m_Name.begin());
                ImGui::OpenPopup("Save lighting preset");
            }
            ImGui::EndDisabled();
            ImGui::SameLine();
            if(Tool("reset",Glyph::Undo,nullptr,"Reset lighting to project default",Fill::Raised,27,25)) preview.Restore();
            SaveDialog(preview,dialogs);
            ImGui::PushID("mix");
            if(Scalar("Exposure",preview.m_Lighting.m_ExposureEV,-6,6,"%+.2f EV")) preview.m_Changed=true;
            auto day=GetDay(preview);
            bool change=false,overrideRig=!day.m_bUseSceneLights;
            if(ImGui::Checkbox("Override sun & sky",&overrideRig))
            {
                day.m_bUseSceneLights=!overrideRig;
                if(overrideRig && day.m_ToSun.IsNearlyZero()) CopySceneRig(context,day);
                change=true;
            }
            if(width>260)
            {
                ImGui::SameLine();
                ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(),ImGui::GetWindowWidth()-116.f));
                (void)Tool("compare",Glyph::Eye,"Compare","Hold to see project defaults",Fill::Raised,99,25);
                preview.m_Compare=ImGui::IsItemActive();
            }
            if(overrideRig)
            {
                change|=SunControl(day);
                change|=Rgb("Sun color",day.m_SunColor);
                change|=Rgb("Sky color",day.m_SkyColor);
                change|=Rgb("Ground",day.m_GroundColor);
                change|=Scalar("Sky strength",day.m_SkyIntensity,0.f,4.f);
            }
            else
            {
                ImGui::SeparatorText("Scene lights");
                ImGui::TextWrapped("The level controls the sun and sky. Enable the override to adjust them in this preset.");
                ImGui::Spacing();
                ImGui::TextDisabled("F6   Next preset");
                ImGui::TextDisabled("Ctrl + Shift + L   Leave mixer");
            }
            if(change)
            {
                preview.m_Lighting.m_Daylight=day;
                preview.m_Changed=true;
            }
            ImGui::PopID();
        }
        ImGui::End();
    }

    void DrawLightingDetails(EditorContext& context,EditorSceneDialogs& dialogs,const DebugUI::DebugUIFrameContext& frame)
    {
        if(ImGui::Begin("Inspector"))
        {
            using namespace UI;
            auto& preview=context.GetLightingPreview();
            if(dialogs.m_ShowLights)
            {
                DrawSceneLightDetails(context,dialogs);
                ImGui::End();
                return;
            }
            auto& light=preview.m_Lighting;
            auto day=GetDay(preview);
            PaneHeading(Glyph::Sky,"Environment","Lighting");
            ImGui::PushID("lighting details");
            ImGui::PushStyleColor(ImGuiCol_Header,Layer);
            constexpr auto open=ImGuiTreeNodeFlags_DefaultOpen;
            if(ImGui::CollapsingHeader("Environment & indirect light",open))
            {
                bool changed=Rgb("Tint",day.m_EnvironmentTint);
                changed|=Scalar("Intensity",day.m_EnvironmentIntensity,0.f,4.f);
                changed|=Scalar("Rotation",day.m_EnvironmentYawDegrees,-360.f,360.f,"%.0f deg");
                changed|=Scalar("Local lights",day.m_LocalLightScale,0.f,8.f,"%.2f x");
                changed|=Scalar("Emission",day.m_EmissiveScale,0.f,8.f,"%.2f x");
                if(changed)
                {
                    light.m_Daylight=day;
                    preview.m_Changed=true;
                }
            }
            if(ImGui::CollapsingHeader("Camera",open))
            {
                preview.m_Changed|=ImGui::Checkbox("Photographic camera",&light.m_bPhotographicCamera);
                ImGui::BeginDisabled(!light.m_bPhotographicCamera);
                preview.m_Changed|=Scalar("Adaptation",light.m_CameraExposureRangeEV,0,4,"%.2f EV");
                preview.m_Changed|=Scalar("Bloom",light.m_CameraBloom,0,.5f,"%.3f");
                preview.m_Changed|=Scalar("Vignette",light.m_CameraVignette,0,.7f);
                ImGui::EndDisabled();
                preview.m_Changed|=ImGui::Checkbox("Filmic tone curve",&light.m_bFilmicToneCurve);
            }
            if(ImGui::CollapsingHeader("Quality",open))
            {
                preview.m_Changed|=ImGui::Checkbox("Diffuse GI",&light.m_bEnableDiffuseGI);
                ImGui::BeginDisabled(!light.m_bEnableDiffuseGI);
                preview.m_Changed|=ImGui::Checkbox("Second bounce",&light.m_bEnableDiffuseGISecondBounce);
                ImGui::EndDisabled();
                preview.m_Changed|=ImGui::Checkbox("Virtual shadow maps",&light.m_bEnableVirtualShadowMaps);
                preview.m_Changed|=ImGui::Checkbox("Temporal antialiasing",&light.m_bTemporalAA);
                preview.m_Changed|=ImGui::Checkbox("Screen space reflections",&light.m_bScreenReflections);
                preview.m_Changed|=ImGui::Checkbox("Ambient occlusion",&light.m_bEnableAmbientOcclusion);
                ImGui::BeginDisabled(!light.m_bEnableAmbientOcclusion);
                preview.m_Changed|=Scalar("AO strength",light.m_AmbientOcclusionStrength,0,3);
                ImGui::EndDisabled();
            }
            ImGui::PopStyleColor();
            if(const auto* stats=frame.m_SceneStats)
            {
                ImGui::SeparatorText("Last frame");
                ImGui::TextDisabled("%u GI probes    %u shadow pages",
                    unsigned(stats->m_DiffuseGI.m_ProbeCount),unsigned(stats->m_VirtualShadow.m_ResidentPages));
                ImGui::TextDisabled("Reflections %s    HDR sky %s",
                    stats->m_bScreenReflections?"on":"off",stats->m_bPhotographedSky?"on":"off");
            }
            ImGui::PopID();
        }
        ImGui::End();
    }
}
#endif
