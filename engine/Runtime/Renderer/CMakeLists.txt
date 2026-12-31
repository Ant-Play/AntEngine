add_library(AntRenderer STATIC
  Public/BasePassProcessor.h
  Public/FirstLightRenderer.h
  Public/MaterialRenderResource.h
  Public/ProjectRenderSettings.h
  Public/RenderScene.h
  Public/SceneRenderer.h
  Public/SceneTransformPreview.h
  Public/SceneLightPreview.h
  Public/SceneVisibility.h
  Public/StaticMeshRenderResource.h
  Public/VirtualRendering.h
  Private/BasePassProcessor.cpp
  Private/FirstLightRenderer.cpp
  Private/MaterialRenderResource.cpp
  Private/ProjectRenderSettings.cpp
  Private/RenderScene.cpp
  Private/SceneRenderer.cpp
  Private/SceneDrawSubmission.cpp
  Private/EditorGrid.cpp
  Private/ScreenOcclusion.cpp
  Private/TemporalLighting.h
  Private/TemporalLighting.cpp
  Private/MotionVectors.cpp
  Private/SceneDrawSubmission.h
  Private/DaylightSky.cpp
  Private/DaylightSky.h
  Private/DiffuseGI.cpp
  Private/DiffuseGI.h
  Private/DiffuseGIDynamicTrace.inl
  Private/DiffuseGIStaticTrace.inl
  Private/DiffuseGIProbeSchedule.cpp
  Private/DiffuseGIProbeSchedule.h
  Private/VirtualShadowMap.cpp
  Private/VirtualShadowMap.h
  Private/SceneVisibility.cpp
  Private/StaticMeshRenderResource.cpp
  Private/VirtualSceneRendering.cpp
  Private/VirtualSceneRendering.h
)

add_library(Ant::Renderer ALIAS AntRenderer)

target_include_directories(AntRenderer
  PUBLIC
    Public
  PRIVATE
    Private
)

target_link_libraries(AntRenderer
  PUBLIC
  Ant::Application
  Ant::Core
  Ant::RHI
  Ant::RenderCore
  Ant::Scene
  PRIVATE
  Ant::Asset
  Ant::DebugUI
)

ant_configure_target(AntRenderer)
