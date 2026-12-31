# Hash the linked preview producer, including its native dependencies.
# A rebuilt UI must not invalidate the project's virtual mesh and texture data.
foreach(lib IN ITEMS ASSET CORE REFLECTION)
  if(NOT EXISTS "${${lib}}")
    message(FATAL_ERROR "Missing ${lib} library for virtual asset cache identity")
  endif()
  file(SHA256 "${${lib}}" "${lib}_HASH")
endforeach()
string(SHA256 signature "Ant virtual preview v1|${ASSET_HASH}|${CORE_HASH}|${REFLECTION_HASH}")
get_filename_component(parent "${OUTPUT}" DIRECTORY)
file(MAKE_DIRECTORY "${parent}")
file(CONFIGURE OUTPUT "${OUTPUT}"
  CONTENT "#pragma once\n#define ANT_VIRTUAL_BUILDER_FINGERPRINT \"@signature@\"\n"
  @ONLY NEWLINE_STYLE LF)
