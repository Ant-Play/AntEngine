add_library(AntRenderer STATIC
  Public/BasePassProcessor.h
  Public/FirstLightRenderer.h
  Public/RenderScene.h
  Public/SceneRenderer.h
  Public/StaticMeshRenderResource.h
  Private/BasePassProcessor.cpp
  Private/FirstLightRenderer.cpp
  Private/RenderScene.cpp
  Private/SceneRenderer.cpp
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
  Ant::DebugUI
  Ant::RHI
  Ant::RenderCore
  Ant::Scene
  PRIVATE
  Ant::Asset
)

if(WIN32)
  target_link_libraries(AntRenderer PRIVATE
    Ant::D3D12RHI
  )

  target_compile_definitions(AntRenderer PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
  )
endif()

ant_configure_target(AntRenderer)
