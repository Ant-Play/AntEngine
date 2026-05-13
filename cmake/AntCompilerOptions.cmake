function(ant_add_header_dependency_fallback target_name)
  file(GLOB_RECURSE ant_project_headers CONFIGURE_DEPENDS
    "${PROJECT_SOURCE_DIR}/engine/*.h"
    "${PROJECT_SOURCE_DIR}/engine/*.hpp"
    "${PROJECT_SOURCE_DIR}/tests/*.h"
    "${PROJECT_SOURCE_DIR}/tests/*.hpp"
  )

  if(NOT ant_project_headers)
    return()
  endif()

  get_target_property(ant_target_sources ${target_name} SOURCES)
  if(NOT ant_target_sources)
    return()
  endif()

  foreach(ant_target_source IN LISTS ant_target_sources)
    if(ant_target_source MATCHES "\\.(c|cc|cxx|cpp)$")
      set_property(SOURCE "${ant_target_source}" APPEND PROPERTY OBJECT_DEPENDS ${ant_project_headers})
    endif()
  endforeach()
endfunction()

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

  # Conservative fallback for MSVC/Ninja localized /showIncludes dependency issues.
  ant_add_header_dependency_fallback(${target_name})
endfunction()
