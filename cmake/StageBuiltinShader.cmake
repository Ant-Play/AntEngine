# Several executables can share one runtime directory. Only writers to the
# same shader library need serialization, including across concurrent builds.
cmake_minimum_required(VERSION 3.26)

if(NOT DEFINED shader_source OR NOT DEFINED shader_dir OR NOT DEFINED lock_root)
  message(FATAL_ERROR "Missing built-in shader staging paths")
endif()
cmake_path(NORMAL_PATH shader_dir OUTPUT_VARIABLE key)
if(WIN32)
  string(TOLOWER "${key}" key)
endif()
string(SHA256 identifier "${key}")
file(MAKE_DIRECTORY "${lock_root}" "${shader_dir}")
file(LOCK "${lock_root}/${identifier}.lock" GUARD PROCESS TIMEOUT 60)
file(COPY_FILE "${shader_source}" "${shader_dir}/AntBuiltin.ashlib"
     ONLY_IF_DIFFERENT INPUT_MAY_BE_RECENT)
