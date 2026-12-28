add_executable(AntRuntime src/Main.cpp src/RuntimeFrameTrace.cpp src/RuntimeFrameTrace.h
  src/RuntimePresentTelemetry.cpp src/RuntimePresentTelemetry.h
  src/RuntimeFramePacer.cpp src/RuntimeFramePacer.h
  src/RuntimeWalkRoute.cpp src/RuntimeWalkRoute.h)
target_link_libraries(AntRuntime PRIVATE Ant::Application Ant::GameFramework Ant::NullRHI Ant::Renderer)
if(WIN32)
  target_sources(AntRuntime PRIVATE src/RuntimePhysicsPanel.cpp src/RuntimePhysicsPanel.h)
  target_link_libraries(AntRuntime PRIVATE Ant::DebugUI Ant::ImGui)
  target_sources(AntRuntime PRIVATE src/RuntimePresentation.cpp src/RuntimePresentation.h src/RuntimeHud.cpp src/RuntimeHud.h)
  target_sources(AntRuntime PRIVATE "${PROJECT_SOURCE_DIR}/programs/Common/BgraPpmCapture.h")
  target_link_libraries(AntRuntime PRIVATE Ant::D3D12RHI Ant::Audio d2d1 dwrite windowscodecs ole32 user32 gdi32)
  ant_stage_builtin_shaders(AntRuntime)
endif()
set_target_properties(AntRuntime PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/RuntimeTools")
ant_configure_program(AntRuntime)
