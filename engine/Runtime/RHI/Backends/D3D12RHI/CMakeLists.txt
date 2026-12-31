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
  Private/D3D12ProgramCache.h
  Private/D3D12PipelineLibrary.cpp
  Private/D3D12PipelineLibrary.h
  Private/D3D12Device.h
  Private/D3D12ImGuiDisplay.h
  Private/D3D12Fence.cpp
  Private/D3D12Fence.h
  Private/D3D12FrameDescriptors.cpp
  Private/D3D12FrameDescriptors.h
  Private/D3D12FrameResources.cpp
  Private/D3D12FrameResources.h
  Private/D3D12Helpers.cpp
  Private/D3D12Helpers.h
  Private/D3D12MeshTransformState.h
  Private/D3D12MeshUniformUpload.cpp
  Private/D3D12MeshUniformUpload.h
  Private/D3D12Pipeline.cpp
  Private/D3D12Pipeline.h
  Private/D3D12ProgrammablePipeline.cpp
  Private/D3D12ProgrammablePipeline.h
  Private/D3D12ShaderVisibleDescriptorAllocator.cpp
  Private/D3D12ShaderVisibleDescriptorAllocator.h
  Private/D3D12ShadowPipeline.cpp
  Private/D3D12ShadowPipeline.h
  Private/D3D12SwapChain.cpp
  Private/D3D12SwapChain.h
  Private/D3D12Texture.cpp
  Private/D3D12Texture.h
  Private/D3D12TransientHeap.cpp
  Private/D3D12UploadPages.cpp
  Private/D3D12UploadPages.h
  Private/D3D12RHI.cpp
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
  Ant::RenderCore
)

target_link_libraries(AntD3D12RHI PRIVATE
  Ant::ImGui
  d3d12
  dxgi
  dxguid
)

target_compile_definitions(AntD3D12RHI PRIVATE
  NOMINMAX
  WIN32_LEAN_AND_MEAN
)

ant_configure_target(AntD3D12RHI)

# Optional local WinPixEventRuntime NuGet extraction. Builds without it retain
# RenderGraph pass names and skip native PIX events. Keep the DLL delay-loaded
# so staged programs can run without the profiling runtime.
set(ANT_WINPIX_EVENT_RUNTIME_ROOT "" CACHE PATH "Root of extracted WinPixEventRuntime package")
if(MSVC AND CMAKE_SIZEOF_VOID_P EQUAL 8 AND ANT_WINPIX_EVENT_RUNTIME_ROOT)
  set(ant_pix_arch x64)
  if(CMAKE_GENERATOR_PLATFORM MATCHES "^[Aa][Rr][Mm]64$" OR CMAKE_SYSTEM_PROCESSOR MATCHES "^[Aa][Rr][Mm]64$")
    set(ant_pix_arch ARM64)
  endif()
  find_path(ant_pix_include pix3.h
    PATHS "${ANT_WINPIX_EVENT_RUNTIME_ROOT}/include/WinPixEventRuntime"
    NO_DEFAULT_PATH NO_CACHE
  )
  find_library(ant_pix_import_library WinPixEventRuntime
    PATHS "${ANT_WINPIX_EVENT_RUNTIME_ROOT}/bin/${ant_pix_arch}"
          "${ANT_WINPIX_EVENT_RUNTIME_ROOT}/bin"
    NO_DEFAULT_PATH NO_CACHE
  )
  if(ant_pix_include AND ant_pix_import_library)
    target_include_directories(AntD3D12RHI SYSTEM PRIVATE "${ant_pix_include}")
    target_compile_definitions(AntD3D12RHI PRIVATE ANT_WITH_WINPIX_EVENT_RUNTIME=1 USE_PIX)
    target_link_libraries(AntD3D12RHI PRIVATE "${ant_pix_import_library}" delayimp)
    target_link_options(AntD3D12RHI INTERFACE "/DELAYLOAD:WinPixEventRuntime.dll")
  else()
    message(STATUS "WinPixEventRuntime headers or import library are unavailable; using RenderGraph labels")
  endif()
endif()
