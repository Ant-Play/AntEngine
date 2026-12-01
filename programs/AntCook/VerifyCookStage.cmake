if(NOT DEFINED ANT_COOK OR NOT DEFINED ANT_FIXTURE OR NOT DEFINED ANT_TEST_ROOT)
  message(FATAL_ERROR "Cook/stage test needs executable, fixture, and test root")
endif()
string(RANDOM LENGTH 12 ALPHABET 0123456789abcdef nonce)
set(scope "${ANT_TEST_ROOT}/ant-cook-stage-${nonce}")
set(project "${scope}/Source")
set(stage "${scope}/Staged")
set(moved "${scope}/Relocated Package")
set(cwd "${scope}/Unrelated Working Directory")
file(MAKE_DIRECTORY "${project}" "${cwd}")
file(COPY "${ANT_FIXTURE}/" DESTINATION "${project}")
file(MAKE_DIRECTORY "${project}/Content/Scripts")
set(probe_file "${project}/Content/Scripts/Probe.antscript")
set(probe_script [=[
AntScript 1
BeginPlay SetRootPosition 0.125 0 0
Tick TranslateRoot 0 0.0625 0
Tick MoveRootPerSecond 0 0 0
Tick RotateRootPerSecond 0 0 10
EndPlay TranslateRoot -0.125 0 0.25
]=])
file(WRITE "${probe_file}" "${probe_script}")
file(APPEND "${project}/Content/Scenes/Startup.antscene" [=[

  Component 3 type=ScriptComponent
    ScriptName = "asset://Game/Scripts/Probe.antscript"
]=])

function(success program marker)
  execute_process(COMMAND "${program}" ${ARGN}
    WORKING_DIRECTORY "${cwd}" RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
  if(NOT status STREQUAL "0")
    message(FATAL_ERROR "${program} exited with ${status}\n${output}\n${error}")
  endif()
  string(REGEX MATCH "${marker} ([^\r\n]+)" matched "${output}")
  if(NOT matched)
    message(FATAL_ERROR "Result record missing\n${output}\n${error}")
  endif()
  set(result "${CMAKE_MATCH_1}")
  string(JSON succeeded GET "${result}" success)
  if(NOT succeeded)
    message(FATAL_ERROR "Result reported failure\n${output}\n${error}")
  endif()
  set(result "${result}" PARENT_SCOPE)
endfunction()

function(failure program diagnostic)
  execute_process(COMMAND "${program}" ${ARGN}
    WORKING_DIRECTORY "${cwd}" RESULT_VARIABLE status OUTPUT_VARIABLE output ERROR_VARIABLE error)
  if(status STREQUAL "0" OR NOT "${output}${error}" MATCHES "${diagnostic}")
    message(FATAL_ERROR "Expected failure matching '${diagnostic}'\n${output}\n${error}")
  endif()
endfunction()

set(project_argument "--project=${project}/Sample.antproject")
set(failed "${scope}/FailedStage")
file(RENAME "${probe_file}" "${scope}/Probe.antscript")
failure("${ANT_COOK}" "missing asset asset://Game/Scripts/Probe.antscript"
  "${project_argument}" "--stage=${failed}")
if(EXISTS "${failed}" OR EXISTS "${failed}.cook.json")
  message(FATAL_ERROR "Failed cook published a stage or report")
endif()
file(RENAME "${scope}/Probe.antscript" "${probe_file}")

file(WRITE "${probe_file}" "AntScript 1\nEndPlay MoveRootPerSecond 1 2 3\n")
failure("${ANT_COOK}" "MoveRootPerSecond cannot run during EndPlay"
  "${project_argument}" "--stage=${failed}")
if(EXISTS "${failed}" OR EXISTS "${failed}.cook.json")
  message(FATAL_ERROR "Cook published an invalid native binding")
endif()
file(WRITE "${probe_file}" "${probe_script}")

success("${ANT_COOK}" AntCookResult "${project_argument}" "--stage=${stage}")
string(JSON asset_count GET "${result}" assets)
if(NOT asset_count EQUAL 5 OR NOT EXISTS "${stage}.cook.json" OR EXISTS "${stage}/Cook.json")
  message(FATAL_ERROR "Cooked asset count or provenance placement is wrong")
endif()

file(RENAME "${project}" "${scope}/SourceUnavailable")
file(RENAME "${stage}" "${moved}")
if(DEFINED ANT_WINDOWS AND ANT_WINDOWS)
  set(runtime "${moved}/AntRuntime.exe")
else()
  set(runtime "${moved}/AntRuntime")
endif()
success("${runtime}" AntRuntimeResult --validate-only --rhi=null)
string(JSON scripts GET "${result}" assets Script)
string(JSON materials GET "${result}" assets Material)
string(JSON textures GET "${result}" assets Texture)
if(NOT scripts EQUAL 1 OR NOT materials EQUAL 1 OR NOT textures EQUAL 1)
  message(FATAL_ERROR "Relocated runtime did not load its cooked asset closure")
endif()

if(DEFINED ANT_WINDOWS AND ANT_WINDOWS)
  success("${runtime}" AntRuntimeResult --rhi=null --frames=3)
  string(JSON presented GET "${result}" presented)
  string(JSON draws GET "${result}" draws)
  string(JSON begins GET "${result}" scripts 0 events BeginPlay)
  string(JSON ticks GET "${result}" scripts 0 events Tick)
  string(JSON ends GET "${result}" scripts 0 events EndPlay)
  string(JSON translated GET "${result}" scripts 0 translations Tick)
  string(JSON rotated GET "${result}" scripts 0 rotations Tick)
  string(JSON quaternion_length LENGTH "${result}" scripts 0 rotation)
  string(JSON x GET "${result}" scripts 0 position 0)
  string(JSON y GET "${result}" scripts 0 position 1)
  string(JSON z GET "${result}" scripts 0 position 2)
  if(NOT presented EQUAL 3 OR draws LESS 3 OR NOT begins EQUAL 1 OR NOT ticks EQUAL 3 OR
     NOT ends EQUAL 1 OR NOT translated EQUAL 6 OR NOT rotated EQUAL 3 OR NOT quaternion_length EQUAL 4 OR
     NOT x EQUAL 0 OR NOT y EQUAL 0.1875 OR NOT z EQUAL 0.25)
    message(FATAL_ERROR "Runtime frame or script lifecycle evidence is wrong\n${result}")
  endif()
endif()

file(READ "${moved}/Manifest.json" manifest)
file(READ "${moved}/Runtime.antproject" descriptor)
if(ANT_WINDOWS)
  file(RENAME "${moved}/Shaders/AntBuiltin.ashlib" "${scope}/offline.ashlib")
  failure("${runtime}" "missing or redirected stage path Shaders/AntBuiltin.ashlib" --validate-only)
  file(RENAME "${scope}/offline.ashlib" "${moved}/Shaders/AntBuiltin.ashlib")
endif()
string(JSON asset_file GET "${manifest}" Assets 0 File Path)
file(COPY_FILE "${moved}/${asset_file}" "${scope}/OriginalAsset")
file(APPEND "${moved}/${asset_file}" "damaged")
failure("${runtime}" "hash mismatch for staged file ${asset_file}" --validate-only)
file(COPY_FILE "${scope}/OriginalAsset" "${moved}/${asset_file}")

string(JSON invalid_manifest SET "${manifest}" Assets 0 File Path "\"../outside.antmesh\"")
file(WRITE "${moved}/Manifest.json" "${invalid_manifest}")
file(SHA256 "${moved}/Manifest.json" invalid_hash)
string(JSON invalid_descriptor SET "${descriptor}" Manifest Sha256 "\"${invalid_hash}\"")
file(WRITE "${moved}/Runtime.antproject" "${invalid_descriptor}")
failure("${runtime}" "invalid cooked asset path" --validate-only)

file(REMOVE_RECURSE "${scope}")
