function(ant_stage_builtin_shaders target_name)
  add_custom_target(${target_name}BuiltinShaders
    COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${target_name}>/Shaders"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
      "${PROJECT_BINARY_DIR}/ShaderArtifacts/$<CONFIG>/AntBuiltin.ashlib"
      "$<TARGET_FILE_DIR:${target_name}>/Shaders/AntBuiltin.ashlib"
    VERBATIM
  )
  add_dependencies(${target_name}BuiltinShaders AntShaderArtifacts)
  add_dependencies(${target_name} ${target_name}BuiltinShaders)
endfunction()

set(ant_builtin_shader_dir "${PROJECT_SOURCE_DIR}/engine/Shaders/Private")
file(GLOB_RECURSE ant_builtin_shader_source LIST_DIRECTORIES false CONFIGURE_DEPENDS "${ant_builtin_shader_dir}/*")
set(ant_builtin_shader_artifact "${PROJECT_BINARY_DIR}/ShaderArtifacts/$<CONFIG>/AntBuiltin.ashlib")
add_custom_command(
  OUTPUT "${ant_builtin_shader_artifact}"
  COMMAND $<TARGET_FILE:AntShaderBuild> "${ant_builtin_shader_dir}" "${ant_builtin_shader_artifact}"
  DEPENDS AntShaderBuild ${ant_builtin_shader_source}
  VERBATIM
)
add_custom_target(AntShaderArtifacts ALL DEPENDS "${ant_builtin_shader_artifact}")
