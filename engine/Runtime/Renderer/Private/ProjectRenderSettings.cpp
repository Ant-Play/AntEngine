#include "ProjectRenderSettings.h"

#include "AssetImporter.h"
#include "Serialization/Json.h"

#include <cmath>
#include <stdexcept>
#include <string>

namespace Ant::Render
{
    namespace
    {
        float Scalar(const Ant::Json::Value& field, float minimum, float maximum, const std::string& location)
        {
            const auto integer = field.ReadInt();
            if (!integer && field.GetType() != Ant::Json::ValueType::Number)
                throw std::runtime_error(location + " must be numeric");
            const double value = integer ? static_cast<double>(integer.GetValue()) : field.GetNumber();
            if (!std::isfinite(value) || value < minimum || value > maximum)
                throw std::runtime_error(location + " is outside its supported range");
            return static_cast<float>(value);
        }

        // A project opts into a common desktop baseline. Apply it before reading overrides,
        // independent of the order of fields in JSON. Existing unprofiled projects keep their defaults.
        void ApplyDesktopProfile(ProjectRenderSettings& settings)
        {
            auto& light = settings.m_Lighting;
            light.m_bEnableDiffuseGI = true;
            light.m_bEnableDiffuseGISecondBounce = true;
            light.m_bEnableVirtualShadowMaps = true;
            light.m_VirtualShadowPhysicalPages = 192;
            light.m_VirtualShadowUpdatesPerFrame = 24;
            light.m_DiffuseGIProbeSpacing = 1.65f;
            light.m_DiffuseGIProbesPerFrame = 64;
            light.m_bEnableAmbientOcclusion = true;
            light.m_AmbientOcclusionRadius = .78f;
            light.m_AmbientOcclusionStrength = 1.42f;
            light.m_SunContactShadowLength = .22f;
            light.m_SunShadowAngularRadiusDegrees = .53f;
            light.m_LocalShadowResolution = 256;
            light.m_LocalShadowSourceRadius = .075f;
            light.m_bTemporalAA = true;
            light.m_bScreenReflections = true;
            light.m_ScreenDiffuseStrength = .82f;
            light.m_bFilmicToneCurve = true;
            light.m_bPhotographicCamera = true;
            light.m_CameraExposureRangeEV = .58f;
            light.m_CameraBloom = .043f;
            light.m_CameraVignette = .16f;
            light.m_AerialExtinction = .004f;
            auto& streaming = settings.m_Virtual;
            streaming.m_bEnableVirtualTexture = true;
            streaming.m_bEnableVirtualGeometry = true;
            streaming.m_bGeometryOcclusion = true;
            streaming.m_TexturePoolPages = 1024;
            streaming.m_GeometryPoolPages = 4096;
            streaming.m_UploadBytesPerFrame = 4 * 1024 * 1024;
            streaming.m_PendingPageLimit = 256;
            streaming.m_GeometryPixelError = 1.2f;
        }

        DaylightSettings ReadDaylight(const Ant::Json::Value& field, const std::string& source)
        {
            using Ant::Json::ValueType;
            if (field.GetType() != ValueType::Object) throw std::runtime_error(source + " must be an object");
            const auto& values = field.GetObject();
            const auto required = [&](const char* name) -> const Ant::Json::Value& {
                const auto it = values.find(name);
                if (it == values.end()) throw std::runtime_error(source + " is missing " + name);
                return it->second;
            };
            const auto triple = [&](const char* name, float minimum, float maximum) {
                const auto& vector = required(name);
                if (vector.GetType() != ValueType::Array || vector.GetArray().size() != 3)
                    throw std::runtime_error(source + "." + name + " needs three components");
                std::array<float, 3> result{};
                for (std::size_t i = 0; i < 3; ++i)
                    result[i] = Scalar(vector.GetArray()[i], minimum, maximum, source + "." + name);
                return result;
            };
            const auto color = [&](const char* name) {
                const auto rgb = triple(name, 0, 64);
                return Ant::Math::LinearColor(rgb[0], rgb[1], rgb[2], 1);
            };
            DaylightSettings settings;
            if (const auto it = values.find("UseSceneLights"); it != values.end())
            {
                if (it->second.GetType() != ValueType::Bool) throw std::runtime_error(source + ".UseSceneLights must be boolean");
                settings.m_bUseSceneLights = it->second.GetBool();
            }
            if (!settings.m_bUseSceneLights)
            {
                const auto direction = triple("ToSun", -1, 1);
                settings.m_ToSun = Ant::Math::Vector3(direction[0], direction[1], direction[2]).Normalized();
                if (settings.m_ToSun.IsNearlyZero()) throw std::runtime_error(source + ".ToSun must have a direction");
                settings.m_SunColor = color("SunColor");
                settings.m_SkyColor = color("SkyColor");
                settings.m_GroundColor = color("GroundColor");
                settings.m_SunIntensity = Scalar(required("SunIntensity"), 0, 100000, source + ".SunIntensity");
                settings.m_SkyIntensity = Scalar(required("SkyIntensity"), 0, 100000, source + ".SkyIntensity");
            }
            else if (values.contains("ToSun") || values.contains("SunColor") || values.contains("SkyColor") ||
                     values.contains("GroundColor") || values.contains("SunIntensity") || values.contains("SkyIntensity"))
                throw std::runtime_error(source + " cannot override authored lights with UseSceneLights");
            if (const auto it = values.find("ExposureEV"); it != values.end())
                settings.m_ExposureEV = Scalar(it->second, -20, 20, source + ".ExposureEV");
            if (const auto it = values.find("LocalLightScale"); it != values.end())
                settings.m_LocalLightScale = Scalar(it->second, 0, 128, source + ".LocalLightScale");
            if (const auto it = values.find("EmissiveScale"); it != values.end())
                settings.m_EmissiveScale = Scalar(it->second, 0, 128, source + ".EmissiveScale");
            if (values.contains("EnvironmentTint")) settings.m_EnvironmentTint = color("EnvironmentTint");
            if (const auto it = values.find("EnvironmentIntensity"); it != values.end())
                settings.m_EnvironmentIntensity = Scalar(it->second, 0, 64, source + ".EnvironmentIntensity");
            if (const auto it = values.find("EnvironmentYawDegrees"); it != values.end())
                settings.m_EnvironmentYawDegrees = Scalar(it->second, -360, 360, source + ".EnvironmentYawDegrees");
            if (const auto it = values.find("ReflectionLayer"); it != values.end())
            {
                const auto layer = it->second.ReadInt();
                if (!layer || layer.GetValue() < 0 || layer.GetValue() > 31)
                    throw std::runtime_error(source + ".ReflectionLayer must be an integer from 0 to 31");
                settings.m_ReflectionLayer = static_cast<std::uint32_t>(layer.GetValue());
            }
            for (const auto& [key, unused] : values)
                if (key != "UseSceneLights" && key != "ToSun" && key != "SunColor" && key != "SkyColor" && key != "GroundColor" &&
                    key != "SunIntensity" && key != "SkyIntensity" && key != "LocalLightScale" && key != "ExposureEV" &&
                    key != "EnvironmentTint" && key != "EnvironmentIntensity" && key != "EnvironmentYawDegrees" &&
                    key != "ReflectionLayer" && key != "EmissiveScale")
                    throw std::runtime_error(source + ": unknown daylight setting " + key);
            return settings;
        }
    }

    void ProjectRenderSettings::SelectPreset(std::string_view name)
    {
        const auto preset = m_Presets.find(name);
        if (preset == m_Presets.end()) throw std::runtime_error("unknown authored lighting preset " + std::string(name));
        m_Lighting.m_Daylight = preset->second;
        m_Lighting.m_ExposureEV = preset->second.m_ExposureEV;
        m_ActivePreset = preset->first;
    }

    void ProjectRenderSettings::NextPreset()
    {
        if (m_Presets.empty()) return;
        auto next = m_Presets.upper_bound(m_ActivePreset);
        SelectPreset((next == m_Presets.end() ? m_Presets.begin() : next)->first);
    }

    ProjectRenderSettings ParseProjectRenderSettings(std::string_view bytes, std::string_view source, ProjectRenderSettings result)
    {
        using Ant::Json::ValueType;
        const auto parsed = Ant::Json::Parse(bytes, std::string(source));
        if (!parsed) throw std::runtime_error(std::string(source) + ": " + parsed.GetError().m_Message);
        if (parsed.GetValue().GetType() != ValueType::Object)
            throw std::runtime_error(std::string(source) + " must contain an object");
        const auto& fields = parsed.GetValue().GetObject();
        const auto version = fields.find("Version");
        if (version == fields.end() || !version->second.ReadInt() || version->second.ReadInt().GetValue() != 1)
            throw std::runtime_error(std::string(source) + " requires Version 1");
        if (const auto profile = fields.find("Profile"); profile != fields.end())
        {
            if (profile->second.GetType() != ValueType::String || profile->second.GetString() != "Desktop")
                throw std::runtime_error(std::string(source) + ": unknown render profile");
            ApplyDesktopProfile(result);
        }
        for (const auto& [name, field] : fields)
        {
            const auto invalid = [&] { return std::runtime_error(std::string(source) + ": invalid " + name); };
            const auto toggle = [&]
            {
                if (field.GetType() != ValueType::Bool) throw invalid();
                return field.GetBool();
            };
            const auto integer = [&](int minimum, int maximum)
            {
                const auto value = field.ReadInt();
                if (!value || value.GetValue() < minimum || value.GetValue() > maximum) throw invalid();
                return static_cast<std::uint32_t>(value.GetValue());
            };
            const auto scalar = [&](float minimum, float maximum)
            {
                return Scalar(field, minimum, maximum, std::string(source) + "." + name);
            };
            if (name == "Version" || name == "Profile") continue;
            if (name == "ScreenAntialiasing")
            {
                if (field.GetType() != ValueType::String) throw invalid();
                const auto antialiasing = ParseScreenAntialiasing(field.GetString());
                if (!antialiasing) throw invalid();
                result.m_ScreenAntialiasing = *antialiasing;
            }
            else if (name == "DiffuseGI") result.m_Lighting.m_bEnableDiffuseGI = toggle();
            else if (name == "LocalShadowResolution") result.m_Lighting.m_LocalShadowResolution = integer(0, 512);
            else if (name == "TemporalAA") result.m_Lighting.m_bTemporalAA = toggle();
            else if (name == "ScreenDiffuseStrength") result.m_Lighting.m_ScreenDiffuseStrength = scalar(0, 1);
            else if (name == "ScreenReflections") result.m_Lighting.m_bScreenReflections = toggle();
            else if (name == "AmbientOcclusion") result.m_Lighting.m_bEnableAmbientOcclusion = toggle();
            else if (name == "AerialExtinction") result.m_Lighting.m_AerialExtinction = scalar(0.0f, 0.25f);
            else if (name == "SkinDiffusionMillimeters") result.m_Lighting.m_SkinDiffusionMillimeters = scalar(0, 12);
            else if (name == "LocalWindShadows") result.m_Lighting.m_bLocalWindShadows = toggle();
            else if (name == "MeshInstancing") result.m_Lighting.m_bMeshInstancing = toggle();
            else if (name == "FoliageDetailCulling") result.m_Lighting.m_bFoliageDetailCulling = toggle();
            else if (name == "FoliageWind") result.m_Lighting.m_FoliageWind = scalar(0, .10f);
            else if (name == "PhotographicCamera") result.m_Lighting.m_bPhotographicCamera = toggle();
            else if (name == "CameraExposureRangeEV") result.m_Lighting.m_CameraExposureRangeEV = scalar(0, 4);
            else if (name == "CameraBloom") result.m_Lighting.m_CameraBloom = scalar(0, .5f);
            else if (name == "CameraVignette") result.m_Lighting.m_CameraVignette = scalar(0, .7f);
            else if (name == "CameraFocusMeters") result.m_Lighting.m_CameraFocusMeters = scalar(0, 100000);
            else if (name == "CameraFNumber") result.m_Lighting.m_CameraFNumber = scalar(.8f, 64);
            else if (name == "LocalShadowSourceRadius") result.m_Lighting.m_LocalShadowSourceRadius = scalar(0, .5f);
            else if (name == "FilmicToneCurve") result.m_Lighting.m_bFilmicToneCurve = toggle();
            else if (name == "ReflectionBox")
            {
                if (field.GetType() != ValueType::Array || field.GetArray().size() != 6) throw invalid();
                for (std::size_t i = 0; i < 6; ++i)
                    result.m_Lighting.m_ReflectionBox[i] = Scalar(field.GetArray()[i], i < 3 ? -1.e6f : .01f, 1.e6f,
                        std::string(source) + ".ReflectionBox");
            }
            else if (name == "ReflectionGrid")
            {
                auto& grid = result.m_Lighting.m_ReflectionGridSize;
                if (field.GetType() != ValueType::Array || field.GetArray().size() != grid.size()) throw invalid();
                for (std::size_t i = 0; i < grid.size(); ++i)
                {
                    const auto count = field.GetArray()[i].ReadInt();
                    if (!count || count.GetValue() < 1 || count.GetValue() > 64) throw invalid();
                    grid[i] = static_cast<std::uint32_t>(count.GetValue());
                }
                if (grid[0] * grid[1] > 64) throw invalid();
            }
            else if (name == "InteriorReflectionBoxes")
            {
                auto& boxes = result.m_Lighting.m_InteriorReflectionBoxes;
                if (field.GetType() != ValueType::Array || field.GetArray().size() > boxes.size()) throw invalid();
                boxes = {};
                std::size_t index = 0;
                for (const auto& entry : field.GetArray())
                {
                    if (entry.GetType() != ValueType::Array || entry.GetArray().size() != 6) throw invalid();
                    auto& box = boxes[index++];
                    for (std::size_t i = 0; i < box.size(); ++i)
                        box[i] = Scalar(entry.GetArray()[i], i < 3 ? -1.e6f : .01f, 1.e6f,
                            std::string(source) + ".InteriorReflectionBoxes");
                }
            }
            else if (name == "AmbientOcclusionRadius") result.m_Lighting.m_AmbientOcclusionRadius = scalar(0.0f, 4.0f);
            else if (name == "AmbientOcclusionStrength") result.m_Lighting.m_AmbientOcclusionStrength = scalar(0.0f, 3.0f);
            else if (name == "DiffuseGISecondBounce") result.m_Lighting.m_bEnableDiffuseGISecondBounce = toggle();
            else if (name == "VirtualShadowMaps") result.m_Lighting.m_bEnableVirtualShadowMaps = toggle();
            else if (name == "VirtualTextures") result.m_Virtual.m_bEnableVirtualTexture = toggle();
            else if (name == "ResolveTexturePages") result.m_Virtual.m_bResolveTexturePages = toggle();
            else if (name == "CoalesceTextureFeedback") result.m_Virtual.m_bCoalesceTextureFeedback = toggle();
            else if (name == "VirtualGeometry") result.m_Virtual.m_bEnableVirtualGeometry = toggle();
            else if (name == "ProbeSpacing") result.m_Lighting.m_DiffuseGIProbeSpacing = scalar(0.25f, 8.0f);
            else if (name == "GIProbesPerFrame") result.m_Lighting.m_DiffuseGIProbesPerFrame = integer(0, 4096);
            else if (name == "GISkinProxyCell") result.m_Lighting.m_DiffuseGISkinProxyCell = scalar(0.0f, 0.10f);
            else if (name == "GISkinUpdateInterval") result.m_Lighting.m_DiffuseGISkinUpdateInterval = integer(1, 16);
            else if (name == "ShadowPages") result.m_Lighting.m_VirtualShadowPhysicalPages = integer(1, 256);
            else if (name == "VSMUpdatesPerFrame") result.m_Lighting.m_VirtualShadowUpdatesPerFrame = integer(0, 256);
            else if (name == "SunShadowAngularRadiusDegrees") result.m_Lighting.m_SunShadowAngularRadiusDegrees = scalar(0.0f, 5.0f);
            else if (name == "SunContactShadowLength") result.m_Lighting.m_SunContactShadowLength = scalar(0.0f, 1.0f);
            else if (name == "TexturePages") result.m_Virtual.m_TexturePoolPages = integer(0, 16384);
            else if (name == "GeometryPages") result.m_Virtual.m_GeometryPoolPages = integer(0, 32768);
            else if (name == "UploadBytesPerFrame") result.m_Virtual.m_UploadBytesPerFrame = integer(0, 8 * 1024 * 1024);
            else if (name == "PendingPageLimit") result.m_Virtual.m_PendingPageLimit = integer(24, 1024);
            else if (name == "PrincipalTextureAxis") result.m_Virtual.m_bPrincipalTextureAxis = toggle();
            else if (name == "GeometryOcclusion") result.m_Virtual.m_bGeometryOcclusion = toggle();
            else if (name == "GeometryPixelError") result.m_Virtual.m_GeometryPixelError = scalar(0.0f, 128.0f);
            else if (name == "TransientMemory")
            {
                if (field.GetType() != ValueType::String) throw invalid();
                const auto& mode = field.GetString();
                if (mode == "committed") result.m_TransientMode = RenderGraphTransientMode::Committed;
                else if (mode == "placed") result.m_TransientMode = RenderGraphTransientMode::Placed;
                else if (mode == "aliased") result.m_TransientMode = RenderGraphTransientMode::Aliased;
                else throw invalid();
            }
            else if (name == "ExposureEV") result.m_Lighting.m_ExposureEV = scalar(-20.0f, 20.0f);
            else if (name == "LightingPresets")
            {
                if (field.GetType() != ValueType::Object || field.GetObject().empty()) throw invalid();
                for (const auto& [key, preset] : field.GetObject())
                {
                    if (key.empty()) throw invalid();
                    result.m_Presets.insert_or_assign(key, ReadDaylight(preset, std::string(source) + ".LightingPresets." + key));
                }
            }
            else if (name == "DefaultPreset")
            {
                if (field.GetType() != ValueType::String || field.GetString().empty()) throw invalid();
                result.m_ActivePreset = field.GetString();
            }
            else throw std::runtime_error(std::string(source) + ": unknown setting " + name);
        }
        if (result.m_Lighting.m_ReflectionGridSize[0] && result.m_Lighting.m_ReflectionBox[3] <= 0)
            throw std::runtime_error(std::string(source) + ": ReflectionGrid requires ReflectionBox");
        if (result.m_Lighting.m_InteriorReflectionBoxes[0][3] > 0 && result.m_Lighting.m_ReflectionBox[3] <= 0)
            throw std::runtime_error(std::string(source) + ": InteriorReflectionBoxes requires ReflectionBox");
        if (fields.contains("DefaultPreset") || (fields.contains("LightingPresets") && !result.m_ActivePreset.empty()))
            result.SelectPreset(result.m_ActivePreset);
        return result;
    }

    ProjectRenderSettings ReadProjectRenderSettings(const std::filesystem::path& projectRoot)
    {
        const auto file = projectRoot / ProjectRenderConfig;
        if (!std::filesystem::exists(file)) return {};
        const auto bytes = Ant::Asset::ReadAssetSourceFile(file);
        if (!bytes) throw std::runtime_error(bytes.GetError());
        return ParseProjectRenderSettings(bytes.GetValue(), file.string());
    }
}
