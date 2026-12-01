add_library(AntImGui STATIC
  imgui.cpp
  imgui_demo.cpp
  imgui_draw.cpp
  imgui_tables.cpp
  imgui_widgets.cpp
  backends/imgui_impl_dx12.cpp
  backends/imgui_impl_win32.cpp
)

add_library(Ant::ImGui ALIAS AntImGui)

target_include_directories(AntImGui PUBLIC
  .
  backends
)

target_compile_definitions(AntImGui PRIVATE
  NOMINMAX
  WIN32_LEAN_AND_MEAN
)

target_link_libraries(AntImGui PRIVATE
  Ant::RenderCore
  d3d12
  dwmapi
  dxgi
  gdi32
  imm32
  user32
)

ant_configure_target(AntImGui)
