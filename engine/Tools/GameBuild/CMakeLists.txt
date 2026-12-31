add_library(AntGameBuild STATIC
  Public/GameBuild.h
  Public/ScriptCompiler.h
  Private/DerivedAssetCache.cpp
  Private/ManagedGameBuild.cpp
  Private/PrivateRuntime.cpp
  Private/ScriptCompiler.cpp
)
add_library(Ant::GameBuild ALIAS AntGameBuild)
set(virtual_builder_dir "${CMAKE_CURRENT_BINARY_DIR}/Generated/$<CONFIG>")
set(virtual_builder_header "${virtual_builder_dir}/VirtualBuilderIdentity.h")
add_custom_command(OUTPUT "${virtual_builder_header}"
  COMMAND "${CMAKE_COMMAND}"
    "-DOUTPUT=${virtual_builder_header}" "-DASSET=$<TARGET_FILE:AntAsset>"
    "-DCORE=$<TARGET_FILE:AntCore>" "-DREFLECTION=$<TARGET_FILE:AntReflection>"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/Private/VirtualBuilderIdentity.cmake"
  DEPENDS AntAsset AntCore AntReflection "${CMAKE_CURRENT_SOURCE_DIR}/Private/VirtualBuilderIdentity.cmake"
  COMMENT "Fingerprinting the virtual asset builder"
  VERBATIM)
target_sources(AntGameBuild PRIVATE "${virtual_builder_header}")
target_include_directories(AntGameBuild PUBLIC Public PRIVATE "${virtual_builder_dir}")
target_link_libraries(AntGameBuild PUBLIC Ant::GameFramework)
ant_configure_target(AntGameBuild)

function(ant_stage_managed_authoring_sdk target)
  add_custom_target(${target}ManagedAuthoringSDK
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${target}>/SDK"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
      "${PROJECT_SOURCE_DIR}/engine/Runtime/Script/Managed/AntManaged.cs"
      "$<TARGET_FILE_DIR:${target}>/SDK/AntManaged.cs"
    VERBATIM)
  add_dependencies(${target} ${target}ManagedAuthoringSDK)
endfunction()
