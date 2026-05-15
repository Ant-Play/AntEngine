add_library(AntRHI STATIC
  include/Ant/RHI/RHI.h
  include/Ant/RHI/RHIDevice.h
  include/Ant/RHI/RHIFrame.h
  include/Ant/RHI/RHIResource.h
  include/Ant/RHI/RHISwapChain.h
  src/RHI.cpp
)

add_library(Ant::RHI ALIAS AntRHI)

target_include_directories(AntRHI PUBLIC
  include
)

target_link_libraries(AntRHI PUBLIC
  Ant::Core
)

ant_configure_target(AntRHI)
