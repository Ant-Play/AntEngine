add_library(AntRHI STATIC
  Public/RHI.h
  Public/RHIDevice.h
  Public/RHIFrame.h
  Public/RHIResource.h
  Public/RHISwapChain.h
  Private/RHI.cpp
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
