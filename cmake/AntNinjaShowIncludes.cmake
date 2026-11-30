# Ninja matches cl's /showIncludes prefix byte for byte. In a headless localized
# MSVC installation CMake's console-code-page conversion can change those bytes,
# leaving successful compilations with zero recorded header dependencies.
function(ant_detect_ninja_include_prefix)
  set(probe_dir "${CMAKE_CURRENT_BINARY_DIR}/CMakeFiles/AntNinjaIncludes")
  file(MAKE_DIRECTORY "${probe_dir}")
  set(header "${probe_dir}/AntNinjaIncludeProbe.h")
  file(WRITE "${header}" "\n")
  file(WRITE "${probe_dir}/probe.cpp" "#include \"${header}\"\n")
  execute_process(
    COMMAND "${CMAKE_CXX_COMPILER}" /nologo /showIncludes /Zs probe.cpp
    WORKING_DIRECTORY "${probe_dir}"
    OUTPUT_VARIABLE output
    ERROR_QUIET
    RESULT_VARIABLE status
    ENCODING NONE)
  if(status EQUAL 0)
    string(REPLACE "\\" "/" output "${output}")
    string(FIND "${output}" "${header}" offset)
    if(offset GREATER 0)
      string(SUBSTRING "${output}" 0 ${offset} before_header)
      string(REGEX MATCH "[^\r\n]+$" prefix "${before_header}")
      if(prefix)
        set(CMAKE_CL_SHOWINCLUDES_PREFIX "${prefix}" PARENT_SCOPE)
        set(CMAKE_CXX_CL_SHOWINCLUDES_PREFIX "${prefix}" PARENT_SCOPE)
        set(ANT_NINJA_HEADER_DEPS_DETECTED TRUE PARENT_SCOPE)
      endif()
    endif()
  endif()
endfunction()

ant_detect_ninja_include_prefix()
