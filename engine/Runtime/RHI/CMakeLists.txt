add_library(AntRHI STATIC
  Public/RHI.h
  Public/RHIBackend.h
  Public/RHIDevice.h
  Public/RHIFrame.h
  Public/RHIResource.h
  Public/RHIProgrammable.h
  Public/RHITransientHeap.h
  Public/RHISwapChain.h
  Private/RHIBackend.cpp
  Private/RHI.cpp
  Private/RHIProgrammable.cpp
  Private/DxbcShaderReflection.cpp
)

add_library(Ant::RHI ALIAS AntRHI)

target_include_directories(AntRHI
  PUBLIC
    Public
  PRIVATE
    Private
)

target_link_libraries(AntRHI PUBLIC
  Ant::Core
)

ant_configure_target(AntRHI)
