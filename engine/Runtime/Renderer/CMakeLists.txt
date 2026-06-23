add_library(AntRenderer STATIC
  Public/FirstLightRenderer.h
  Public/SceneRenderer.h
  Public/StaticMeshRenderResource.h
  Private/FirstLightRenderer.cpp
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
  Ant::RHI
  Ant::RenderCore
  PRIVATE
  Ant::Asset
  Ant::Scene
)

if(WIN32)
  target_link_libraries(AntRenderer PRIVATE
    Ant::D3D12RHI
    Ant::ImGui
  )

  target_compile_definitions(AntRenderer PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
  )
endif()

ant_configure_target(AntRenderer)
