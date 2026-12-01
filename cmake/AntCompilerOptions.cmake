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

function(ant_configure_visual_studio_target target_name)
  if(NOT MSVC)
    return()
  endif()

  file(RELATIVE_PATH ant_target_folder "${PROJECT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}")
  set_property(TARGET ${target_name} PROPERTY FOLDER "${ant_target_folder}")

  get_target_property(ant_target_sources ${target_name} SOURCES)
  if(NOT ant_target_sources)
    return()
  endif()

  set(ant_absolute_sources)
  foreach(ant_target_source IN LISTS ant_target_sources)
    if(ant_target_source MATCHES "^\\$<")
      continue()
    endif()

    if(IS_ABSOLUTE "${ant_target_source}")
      list(APPEND ant_absolute_sources "${ant_target_source}")
    else()
      list(APPEND ant_absolute_sources "${CMAKE_CURRENT_SOURCE_DIR}/${ant_target_source}")
    endif()
  endforeach()

  if(ant_absolute_sources)
    source_group(TREE "${PROJECT_SOURCE_DIR}" FILES ${ant_absolute_sources})
  endif()
endfunction()

function(ant_configure_target target_name)
  target_compile_features(${target_name} PUBLIC cxx_std_20)

  if(ANT_MEMORY_TRACKING_MODE STREQUAL "AUTO")
    target_compile_definitions(${target_name} PRIVATE
      $<$<CONFIG:Debug>:ANT_MEMORY_TRACKING_MODE=2>
      $<$<NOT:$<CONFIG:Debug>>:ANT_MEMORY_TRACKING_MODE=1>
    )
  else()
    target_compile_definitions(${target_name} PRIVATE
      ANT_MEMORY_TRACKING_MODE=${ANT_MEMORY_TRACKING_MODE}
    )
  endif()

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
    "$<$<CONFIG:Debug>:ANT_DO_CHECK=1;ANT_DO_GUARD_SLOW=1;ANT_DO_ENSURE=1;ANT_NO_LOGGING=0>"
    "$<$<NOT:$<CONFIG:Debug>>:ANT_DO_CHECK=1;ANT_DO_GUARD_SLOW=0;ANT_DO_ENSURE=1;ANT_NO_LOGGING=0>"
  )

  # Use the broad fallback only when native localized include discovery fails.
  if(MSVC AND CMAKE_GENERATOR MATCHES "^Ninja" AND NOT ANT_NINJA_HEADER_DEPS_DETECTED)
    ant_add_header_dependency_fallback(${target_name})
  endif()
  ant_configure_visual_studio_target(${target_name})
endfunction()

function(ant_configure_program target_name)
  ant_configure_target(${target_name})
  if(MSVC)
    target_sources(${target_name} PRIVATE "${PROJECT_SOURCE_DIR}/cmake/WindowsApplication.manifest")
  endif()
endfunction()
