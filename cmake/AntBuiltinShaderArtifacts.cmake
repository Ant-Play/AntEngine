function(ant_stage_builtin_shaders target_name)
  add_custom_target(${target_name}BuiltinShaders
    COMMAND "${CMAKE_COMMAND}"
      "-Dshader_source=${PROJECT_BINARY_DIR}/ShaderArtifacts/$<CONFIG>/AntBuiltin.ashlib"
      "-Dshader_dir=$<TARGET_FILE_DIR:${target_name}>/Shaders"
      "-Dlock_root=${PROJECT_BINARY_DIR}/ShaderArtifacts/StageLocks"
      -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/StageBuiltinShader.cmake"
    VERBATIM
  )
  add_dependencies(${target_name}BuiltinShaders AntShaderArtifacts)
  add_dependencies(${target_name} ${target_name}BuiltinShaders)
endfunction()

set(ant_builtin_shader_dir "${PROJECT_SOURCE_DIR}/engine/Shaders/Private")
file(GLOB_RECURSE ant_builtin_shader_source LIST_DIRECTORIES false CONFIGURE_DEPENDS "${ant_builtin_shader_dir}/*")
set(ant_builtin_shader_artifact "${PROJECT_BINARY_DIR}/ShaderArtifacts/$<CONFIG>/AntBuiltin.ashlib")
set(ANT_DXC_LIBRARY "" CACHE FILEPATH "Absolute dxcompiler.dll path for the offline SM6 permutations")
if(ANT_DXC_LIBRARY)
  get_filename_component(ant_builtin_shader_dxc_name "${ANT_DXC_LIBRARY}" NAME)
  string(TOLOWER "${ant_builtin_shader_dxc_name}" ant_builtin_shader_dxc_name)
  if(NOT IS_ABSOLUTE "${ANT_DXC_LIBRARY}" OR NOT EXISTS "${ANT_DXC_LIBRARY}" OR
      IS_DIRECTORY "${ANT_DXC_LIBRARY}" OR NOT ant_builtin_shader_dxc_name STREQUAL "dxcompiler.dll")
    message(FATAL_ERROR "ANT_DXC_LIBRARY must name an existing absolute dxcompiler.dll file. Received [${ANT_DXC_LIBRARY}]")
  endif()
  set(ant_builtin_shader_dxc "${ANT_DXC_LIBRARY}")
  get_filename_component(ant_builtin_shader_dxc_dir "${ANT_DXC_LIBRARY}" DIRECTORY)
  if(EXISTS "${ant_builtin_shader_dxc_dir}/dxil.dll")
    set(ant_builtin_shader_dxc_validator "${ant_builtin_shader_dxc_dir}/dxil.dll")
  endif()
endif()
set(ant_builtin_shader_compile_options "${PROJECT_BINARY_DIR}/ShaderArtifacts/CompilerSelection.txt")
file(GENERATE OUTPUT "${ant_builtin_shader_compile_options}" CONTENT "DXC=${ant_builtin_shader_dxc}\n")
add_custom_command(
  OUTPUT "${ant_builtin_shader_artifact}"
  COMMAND $<TARGET_FILE:AntShaderBuild> "${ant_builtin_shader_dir}" "${ant_builtin_shader_artifact}" ${ant_builtin_shader_dxc}
  DEPENDS AntShaderBuild ${ant_builtin_shader_source} "${ant_builtin_shader_compile_options}"
    ${ant_builtin_shader_dxc} ${ant_builtin_shader_dxc_validator}
  VERBATIM
)
add_custom_target(AntShaderArtifacts ALL DEPENDS "${ant_builtin_shader_artifact}")
