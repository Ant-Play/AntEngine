add_library(AntGameBuild STATIC
  Public/GameBuild.h
  Public/ScriptCompiler.h
  Private/DerivedAssetCache.cpp
  Private/ManagedGameBuild.cpp
  Private/PrivateRuntime.cpp
  Private/ScriptCompiler.cpp
)
add_library(Ant::GameBuild ALIAS AntGameBuild)
target_include_directories(AntGameBuild PUBLIC Public)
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
