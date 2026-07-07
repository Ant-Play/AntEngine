add_library(AntD3D12RHI STATIC
  Public/D3D12RHI.h
  Private/D3D12Buffer.cpp
  Private/D3D12Buffer.h
  Private/D3D12CommandQueue.cpp
  Private/D3D12CommandQueue.h
  Private/D3D12DeferredDeletionQueue.cpp
  Private/D3D12DeferredDeletionQueue.h
  Private/D3D12DepthBuffer.cpp
  Private/D3D12DepthBuffer.h
  Private/D3D12Device.cpp
  Private/D3D12Device.h
  Private/D3D12Fence.cpp
  Private/D3D12Fence.h
  Private/D3D12FrameResources.cpp
  Private/D3D12FrameResources.h
  Private/D3D12Helpers.cpp
  Private/D3D12Helpers.h
  Private/D3D12MeshTransformState.h
  Private/D3D12MeshUniformUpload.cpp
  Private/D3D12MeshUniformUpload.h
  Private/D3D12Pipeline.cpp
  Private/D3D12Pipeline.h
  Private/D3D12ShaderVisibleDescriptorAllocator.cpp
  Private/D3D12ShaderVisibleDescriptorAllocator.h
  Private/D3D12SwapChain.cpp
  Private/D3D12SwapChain.h
  Private/D3D12Texture.cpp
  Private/D3D12Texture.h
  Private/D3D12RHI.cpp
  ../../../../Shaders/Private/BasePass.ash
)

add_library(Ant::D3D12RHI ALIAS AntD3D12RHI)

target_include_directories(AntD3D12RHI
  PUBLIC
    Public
  PRIVATE
    Private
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
  ANT_SHADER_SOURCE_DIR="${PROJECT_SOURCE_DIR}/engine/Shaders/Private"
  NOMINMAX
  WIN32_LEAN_AND_MEAN
)

ant_configure_target(AntD3D12RHI)
