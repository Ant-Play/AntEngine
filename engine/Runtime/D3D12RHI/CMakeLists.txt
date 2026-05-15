add_library(AntD3D12RHI STATIC
  include/Ant/D3D12RHI/D3D12RHI.h
  src/D3D12CommandQueue.cpp
  src/D3D12CommandQueue.h
  src/D3D12Device.cpp
  src/D3D12Device.h
  src/D3D12Fence.cpp
  src/D3D12Fence.h
  src/D3D12Helpers.cpp
  src/D3D12Helpers.h
  src/D3D12Pipeline.cpp
  src/D3D12Pipeline.h
  src/D3D12SwapChain.cpp
  src/D3D12SwapChain.h
  src/D3D12RHI.cpp
)

add_library(Ant::D3D12RHI ALIAS AntD3D12RHI)

target_include_directories(AntD3D12RHI PUBLIC
  include
)

target_link_libraries(AntD3D12RHI PUBLIC
  Ant::Core
  Ant::RHI
)

target_link_libraries(AntD3D12RHI PRIVATE
  Ant::ImGui
  d3d12
  d3dcompiler
  dxgi
  dxguid
)

target_compile_definitions(AntD3D12RHI PRIVATE
  NOMINMAX
  WIN32_LEAN_AND_MEAN
)

ant_configure_target(AntD3D12RHI)
