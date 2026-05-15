add_library(AntRenderCore STATIC
  include/Ant/RenderCore/FrameRenderContext.h
  include/Ant/RenderCore/RenderFrame.h
  src/RenderFrame.cpp
)

add_library(Ant::RenderCore ALIAS AntRenderCore)

target_include_directories(AntRenderCore PUBLIC
  include
)

target_link_libraries(AntRenderCore PUBLIC
  Ant::Core
  Ant::RHI
)

ant_configure_target(AntRenderCore)
