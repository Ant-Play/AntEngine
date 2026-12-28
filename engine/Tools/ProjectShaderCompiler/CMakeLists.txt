add_library(AntProjectShaderCompiler STATIC
  Public/ProjectShaderCompiler.h
  Private/BuildProjectShaderPack.cpp
  Private/CompileProjectShader.cpp
  Private/ProjectRasterLinkage.cpp
  Private/ProjectRasterLinkage.h
)

add_library(Ant::ProjectShaderCompiler ALIAS AntProjectShaderCompiler)
target_include_directories(AntProjectShaderCompiler PUBLIC Public
  PRIVATE ${PROJECT_SOURCE_DIR}/engine/Runtime/RenderCore/Private)
target_link_libraries(AntProjectShaderCompiler PUBLIC Ant::RenderCore)

if(WIN32)
  target_link_libraries(AntProjectShaderCompiler PRIVATE d3dcompiler)
  target_compile_definitions(AntProjectShaderCompiler PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
endif()

ant_configure_target(AntProjectShaderCompiler)
