add_library(AntRenderer STATIC
  Public/BasePassProcessor.h
  Public/FirstLightRenderer.h
  Public/MaterialRenderResource.h
  Public/RenderScene.h
  Public/SceneRenderer.h
  Public/SceneVisibility.h
  Public/StaticMeshRenderResource.h
  Private/BasePassProcessor.cpp
  Private/FirstLightRenderer.cpp
  Private/MaterialRenderResource.cpp
  Private/RenderScene.cpp
  Private/SceneRenderer.cpp
  Private/SceneDrawSubmission.cpp
  Private/SceneDrawSubmission.h
  Private/SceneVisibility.cpp
  Private/StaticMeshRenderResource.cpp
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
