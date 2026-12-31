#include "RenderScene.h"
#include "MaterialRenderResource.h"
#include "ProjectRenderSettings.h"

#include <catch_amalgamated.hpp>

TEST_CASE("Foliage detail is excluded before shadow cache and caster selection", "[Renderer][Foliage][M42]")
{
    using namespace Ant::Render;
    RenderScene scene;
    auto& plant = scene.AddPrimitive({{1,1},{1,1}});
    CHECK(HasShadowCastingSurface(plant));
    plant.m_FoliageSpecies = 2;
    CHECK(HasShadowCastingSurface(plant));
    plant.m_FoliageLayer = 1;
    CHECK_FALSE(HasShadowCastingSurface(plant));
    plant.m_FoliageLayer = 2;
    CHECK_FALSE(HasShadowCastingSurface(plant));
    plant.m_FoliageLayer = 0;
    CHECK(HasShadowCastingSurface(plant));
}

TEST_CASE("Primitive identity belongs to its scene across reset and move", "[Renderer][Visibility]")
{
    using namespace Ant::Render;
    const RenderPrimitiveKey key{{1,1},{1,1}};
    RenderScene first, second;
    const auto a=first.AddPrimitive(key).m_Id;
    const auto b=second.AddPrimitive(key).m_Id;
    CHECK(first.FindPrimitive(b)==nullptr);
    CHECK(second.FindPrimitive(a)==nullptr);
    second=std::move(first);
    CHECK(second.FindPrimitive(a)!=nullptr);
    CHECK(second.FindPrimitive(b)==nullptr);
    const auto fresh=first.AddPrimitive(key).m_Id;
    CHECK(second.FindPrimitive(fresh)==nullptr);
    second.Reset();
    (void)second.AddPrimitive(key);
    CHECK(second.FindPrimitive(a)==nullptr);
}

TEST_CASE("RenderScene allocates stable primitive ids and reuses slots with new generations", "[Renderer]")
{
    Ant::Render::RenderScene scene;
    const Ant::Render::RenderPrimitiveKey key{
        .m_Actor = Ant::Scene::ActorHandle(1, 1),
        .m_Component = Ant::Scene::ComponentHandle(2, 1),
    };

    Ant::Render::RenderPrimitive& primitive = scene.AddPrimitive(key);

    CHECK(scene.GetPrimitiveCount() == 1);
    CHECK(primitive.m_Key == key);
    CHECK(primitive.m_Id.m_Index == 0);
    CHECK(primitive.m_Id.m_Generation == 1);
    CHECK(Ant::Render::HasDirtyFlag(primitive.m_DirtyFlags, Ant::Render::RenderPrimitiveDirtyFlags::Added));
    CHECK(scene.FindPrimitive(key) == &primitive);
    CHECK(scene.FindPrimitive(primitive.m_Id) == &primitive);

    const Ant::Render::RenderPrimitiveId removedId = primitive.m_Id;
    REQUIRE(scene.RemovePrimitive(key));

    CHECK(scene.GetPrimitiveCount() == 0);
    CHECK(scene.FindPrimitive(key) == nullptr);
    CHECK(scene.FindPrimitive(removedId) == nullptr);

    Ant::Render::RenderPrimitive& replacement = scene.AddPrimitive(key);

    CHECK(scene.GetPrimitiveCount() == 1);
    CHECK(replacement.m_Id.m_Index == removedId.m_Index);
    CHECK(replacement.m_Id.m_Generation == removedId.m_Generation + 1);
}

TEST_CASE("RenderPrimitive transform updates preserve previous local-to-world", "[Renderer]")
{
    Ant::Render::RenderPrimitive primitive;
    const Ant::Math::Matrix4x4 first =
        Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(1.0, 2.0, 3.0));
    const Ant::Math::Matrix4x4 second =
        Ant::Math::Matrix4x4::Translation(Ant::Math::Vector3(4.0, 5.0, 6.0));

    CHECK(primitive.m_LocalToWorld.IsNearlyEqual(Ant::Math::Matrix4x4::Identity()));
    CHECK(primitive.m_PreviousLocalToWorld.IsNearlyEqual(Ant::Math::Matrix4x4::Identity()));

    CHECK(primitive.SetLocalToWorld(first));
    CHECK(primitive.m_LocalToWorld.IsNearlyEqual(first));
    CHECK(primitive.m_PreviousLocalToWorld.IsNearlyEqual(Ant::Math::Matrix4x4::Identity()));
    CHECK(Ant::Render::HasDirtyFlag(primitive.m_DirtyFlags, Ant::Render::RenderPrimitiveDirtyFlags::Transform));

    primitive.ClearDirtyFlags();
    CHECK_FALSE(primitive.SetLocalToWorld(first));
    CHECK(primitive.m_PreviousLocalToWorld.IsNearlyEqual(first));
    CHECK(primitive.m_DirtyFlags == Ant::Render::RenderPrimitiveDirtyFlags::None);

    CHECK(primitive.SetLocalToWorld(second));
    CHECK(primitive.m_LocalToWorld.IsNearlyEqual(second));
    CHECK(primitive.m_PreviousLocalToWorld.IsNearlyEqual(first));

    primitive.ClearDirtyFlags();
    CHECK_FALSE(primitive.SetLocalToWorld(second));
    CHECK(primitive.m_LocalToWorld.IsNearlyEqual(second));
    CHECK(primitive.m_PreviousLocalToWorld.IsNearlyEqual(second));
    CHECK(primitive.m_DirtyFlags == Ant::Render::RenderPrimitiveDirtyFlags::None);
}

TEST_CASE("RenderScene removes primitives not seen during sync", "[Renderer]")
{
    Ant::Render::RenderScene scene;
    Ant::Render::RenderPrimitive& first = scene.AddPrimitive(
        Ant::Render::RenderPrimitiveKey{
            .m_Actor = Ant::Scene::ActorHandle(1, 1),
            .m_Component = Ant::Scene::ComponentHandle(1, 1),
        });
    scene.AddPrimitive(
        Ant::Render::RenderPrimitiveKey{
            .m_Actor = Ant::Scene::ActorHandle(2, 1),
            .m_Component = Ant::Scene::ComponentHandle(1, 1),
        });

    const std::uint64_t syncSerial = scene.BeginSync();
    scene.MarkSeen(first, syncSerial);

    CHECK(scene.RemoveUnseen(syncSerial) == 1);
    CHECK(scene.GetPrimitiveCount() == 1);
    CHECK(scene.FindPrimitive(first.m_Key) == &first);
}

TEST_CASE("Desktop lighting follows editable scene lights and permits per-project overrides", "[Renderer][Daylight]")
{
    using namespace Ant::Render;
    const auto original = ParseProjectRenderSettings(R"({"Version":1})","original");
    CHECK_FALSE(original.m_Lighting.m_bEnableDiffuseGI);
    CHECK_FALSE(original.m_Lighting.m_bEnableVirtualShadowMaps);
    const auto defaults = ParseProjectRenderSettings(R"({"Version":1,"Profile":"Desktop",
        "DefaultPreset":"Custom","LightingPresets":{"Custom":{"UseSceneLights":true,"ExposureEV":-0.5}}})","custom");
    const auto& light = defaults.m_Lighting;
    REQUIRE(light.m_Daylight);
    CHECK(light.m_Daylight->m_bUseSceneLights);
    CHECK(light.m_ExposureEV == -.5f);
    CHECK(light.m_bEnableDiffuseGI);
    CHECK(light.m_bEnableDiffuseGISecondBounce);
    CHECK(light.m_bEnableVirtualShadowMaps);
    CHECK(light.m_bEnableAmbientOcclusion);
    CHECK(light.m_bScreenReflections);
    CHECK(light.m_bTemporalAA);
    CHECK(light.m_bPhotographicCamera);
    CHECK(defaults.m_Virtual.m_bEnableVirtualTexture);
    CHECK(defaults.m_Virtual.m_bEnableVirtualGeometry);
    const auto tuned = ParseProjectRenderSettings(
        R"({"DiffuseGI":false,"Version":1,"Profile":"Desktop","VirtualGeometry":false})","tuned");
    CHECK_FALSE(tuned.m_Lighting.m_bEnableDiffuseGI);
    CHECK_FALSE(tuned.m_Virtual.m_bEnableVirtualGeometry);
    CHECK(tuned.m_Lighting.m_bScreenReflections);
    CHECK_THROWS(ParseProjectRenderSettings(R"({"Version":1,"Profile":"typo"})","bad"));
    CHECK_THROWS(ParseProjectRenderSettings(R"({"Version":1,"LightingPresets":{
        "conflict":{"UseSceneLights":true,"SunIntensity":5}}})","bad"));
}

TEST_CASE("Exterior reflection grids are bounded and require a projection volume", "[Renderer][Daylight]")
{
    using namespace Ant::Render;
    const auto parse = [](std::string_view shape) {
        std::string json = R"({"Version":1,"ReflectionBox":[-2,4,1,7,15,3],"ReflectionGrid":)";
        json.append(shape);
        return ParseProjectRenderSettings(json + "}", "exterior test").m_Lighting;
    };
    CHECK_THROWS(parse("[0,1]"));
    CHECK_THROWS(parse("[8,9]"));
    CHECK_THROWS(parse("[1.25,3]"));
    CHECK_THROWS(parse("[3]"));
    CHECK_THROWS(ParseProjectRenderSettings(R"({"Version":1,"ReflectionGrid":[2,4]})", "no box"));
    const auto street = parse("[1,6]");
    CHECK(street.m_ReflectionGridSize[0] == 1);
    CHECK(street.m_ReflectionGridSize[1] == 6);
    ForwardLightUniformData light;
    CHECK(light.ToRHI().m_ReflectionGrid[0] == 0);
    light.m_ReflectionGrid = {3, 5, 6, 1};
    const auto upload = light.ToRHI();
    for (unsigned i = 0; i < 4; ++i)
        CHECK(upload.m_ReflectionGrid[i] == light.m_ReflectionGrid[i]);
}

TEST_CASE("Emission follows the lighting preset independently of point lights", "[Renderer][Daylight]")
{
    using namespace Ant::Render;
    const auto load = [](std::string_view extra) {
        std::string config = R"({"Version":1,"DefaultPreset":"test","LightingPresets":{"test":{
            "ToSun":[0,0,1],"SunColor":[1,1,1],"SkyColor":[1,1,1],"GroundColor":[0,0,0],
            "SunIntensity":4,"SkyIntensity":1,"LocalLightScale":0.25)";
        config.append(extra);
        config += "}}}";
        return ParseProjectRenderSettings(config, "preset test");
    };
    const auto legacy = load("");
    REQUIRE(legacy.m_Lighting.m_Daylight);
    CHECK(legacy.m_Lighting.m_Daylight->m_EmissiveScale == 1.f);
    const auto dim = load(R"(,"EmissiveScale":0.125)");
    REQUIRE(dim.m_Lighting.m_Daylight);
    const auto& preset = *dim.m_Lighting.m_Daylight;
    CHECK(preset.m_EmissiveScale == .125f);
    CHECK(preset.m_LocalLightScale == .25f);
    ForwardLightUniformData light;
    CHECK(light.ToRHI().m_LocalLightBufferOrigin[3] == 0.f);
    light.m_EmissiveScale = preset.m_EmissiveScale;
    CHECK(light.ToRHI().m_LocalLightBufferOrigin[3] == -.875f);
    CHECK_THROWS(load(R"(,"EmissiveScale":-1)"));
    CHECK_THROWS(load(R"(,"EmissiveScale":129)"));
}
