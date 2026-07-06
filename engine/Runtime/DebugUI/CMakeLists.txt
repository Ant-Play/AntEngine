add_library(AntDebugUI STATIC
  Public/DebugUIFrame.h
  Public/DebugUIPanel.h
  Public/DebugUISystem.h
  Private/D3D12DebugUIBackend.cpp
  Private/DebugUISystem.cpp
)

add_library(Ant::DebugUI ALIAS AntDebugUI)

target_include_directories(AntDebugUI
  PUBLIC
    Public
  PRIVATE
    Private
)

target_link_libraries(AntDebugUI
  PUBLIC
    Ant::Application
    Ant::Core
    Ant::RHI
)

if(WIN32)
  target_link_libraries(AntDebugUI PRIVATE
    Ant::D3D12RHI
    Ant::ImGui
  )

  target_compile_definitions(AntDebugUI PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
  )
endif()

ant_configure_target(AntDebugUI)
