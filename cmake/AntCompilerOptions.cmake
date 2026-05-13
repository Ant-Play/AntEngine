function(ant_configure_target target_name)
  target_compile_features(${target_name} PUBLIC cxx_std_20)

  if(MSVC)
    target_compile_options(${target_name} PRIVATE
      /W4
      /permissive-
      /Zc:__cplusplus
      /Zc:preprocessor
    )
  else()
    target_compile_options(${target_name} PRIVATE
      -Wall
      -Wextra
      -Wpedantic
    )
  endif()

  target_compile_definitions(${target_name} PRIVATE
    $<$<CONFIG:Debug>:ANT_DEBUG=1>
    $<$<CONFIG:Release>:ANT_RELEASE=1>
    $<$<CONFIG:RelWithDebInfo>:ANT_RELEASE=1>
    $<$<CONFIG:MinSizeRel>:ANT_RELEASE=1>
  )
endfunction()
