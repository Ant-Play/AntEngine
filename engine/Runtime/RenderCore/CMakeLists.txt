add_library(AntRenderCore STATIC
  Public/FrameRenderContext.h
  Public/MeshBatch.h
  Public/PrimitiveUniformData.h
  Public/RenderCamera.h
  Public/RenderFrame.h
  Public/RenderMesh.h
  Public/RenderRelativeMatrix.h
  Public/ViewUniformData.h
  Private/RenderFrame.cpp
)

add_library(Ant::RenderCore ALIAS AntRenderCore)

target_include_directories(AntRenderCore
  PUBLIC
    Public
  PRIVATE
    Private
)

target_link_libraries(AntRenderCore PUBLIC
  Ant::Core
  Ant::RHI
)

ant_configure_target(AntRenderCore)
