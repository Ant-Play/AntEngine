add_library(AntRenderCore STATIC
  Public/BasePassShaderTypes.h
  Public/FrameRenderContext.h
  Public/ForwardLightUniformData.h
  Public/MeshBatch.h
  Public/MeshShaderLayout.h
  Public/NormalTransform.h
  Public/PrimitiveUniformData.h
  Public/ProjectShaderPack.h
  Public/RenderCamera.h
  Public/LevelSequence.h
  Private/LevelSequence.cpp
  Public/RenderFrame.h
  Public/RenderGraph.h
  Public/RenderGraphBuilder.h
  Public/RenderGraphPass.h
  Public/RenderGraphResource.h
  Public/RenderGraphTransientPool.h
  Public/RenderMesh.h
  Public/RenderResource.h
  Public/RenderRelativeMatrix.h
  Public/ShaderArtifact.h
  Public/ViewUniformData.h
  Private/NormalTransform.cpp
  Private/ProjectShaderPack.cpp
  Private/ProjectShaderPackFormat.h
  Private/RenderFrame.cpp
  Private/RenderGraphBuilder.cpp
  Private/RenderGraphTransientPool.cpp
  Private/RenderGraphTransientPlacement.cpp
  Private/RenderResource.cpp
  Private/ShaderArtifact.cpp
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
