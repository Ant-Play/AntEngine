cmake_minimum_required(VERSION 3.26)

string(RANDOM LENGTH 16 ALPHABET 0123456789abcdef run_id)
set(run "${SCRATCH}/prefab-commands-${run_id}")
set(project "${run}/Prefabs.antproject")
set(prefab "${run}/Content/Module.antprefab")
set(scene "${run}/Content/PrefabScene.antscene")
file(MAKE_DIRECTORY "${run}/Content")
file(WRITE "${project}"
  [=[{"FileVersion":1,"Name":"Prefabs","ContentRoots":[{"Name":"Game","Path":"Content"}]}]=])

function(commands exit_code input)
  string(CONFIGURE "${input}" script @ONLY)
  file(WRITE "${run}/commands.json" "${script}")
  execute_process(COMMAND "${EDITOR}" --project "${project}" --scene-commands "${run}/commands.json"
    WORKING_DIRECTORY "${run}" RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE errors TIMEOUT 45)
  if(NOT "${result}" STREQUAL "${exit_code}")
    message(FATAL_ERROR "Expected exit ${exit_code}, got ${result}\n${output}\n${errors}\n${run}")
  endif()
  set(response "${output}" PARENT_SCOPE)
endfunction()

function(expect expected)
  string(JSON type TYPE "${response}" ${ARGN})
  string(JSON actual GET "${response}" ${ARGN})
  if(NOT type STREQUAL "STRING" OR NOT "${actual}" STREQUAL "${expected}")
    message(FATAL_ERROR "Expected string '${expected}' at ${ARGN}, got ${type} '${actual}'\n${response}")
  endif()
endfunction()

function(expect_number expected)
  string(JSON type TYPE "${response}" ${ARGN})
  string(JSON actual GET "${response}" ${ARGN})
  if(NOT type STREQUAL "NUMBER" OR NOT actual EQUAL expected)
    message(FATAL_ERROR "Expected number ${expected} at ${ARGN}, got ${type} '${actual}'\n${response}")
  endif()
endfunction()

function(expect_bool expected)
  string(JSON type TYPE "${response}" ${ARGN})
  string(JSON actual GET "${response}" ${ARGN})
  if(NOT type STREQUAL "BOOLEAN" OR NOT "${actual}" STREQUAL "${expected}")
    message(FATAL_ERROR "Expected boolean ${expected} at ${ARGN}, got ${type} '${actual}'\n${response}")
  endif()
endfunction()

function(expect_length expected)
  string(JSON length LENGTH "${response}" ${ARGN})
  if(NOT length EQUAL expected)
    message(FATAL_ERROR "Expected ${expected} entries at ${ARGN}, got ${length}\n${response}")
  endif()
endfunction()

function(expect_override_location result)
  expect_length(3 results ${result} properties RelativeTransform location)
  expect_number(4 results ${result} properties RelativeTransform location 0)
  expect_number(5 results ${result} properties RelativeTransform location 1)
  expect_number(6 results ${result} properties RelativeTransform location 2)
endfunction()

commands(0 [=[{"commands":[
  {"op":"create-actor","label":"Module","as":"source"},
  {"op":"add-component","target":"$source","type":"SceneComponent","as":"child"},
  {"op":"create-prefab","path":"asset://Game/Module.antprefab"},
  {"op":"assets"},
  {"op":"place-prefab","asset":"asset://Game/Module.antprefab","as":"a"},
  {"op":"inspect-prefab","target":"$a"},
  {"op":"place-prefab","asset":"asset://Game/Module.antprefab","as":"b"},
  {"op":"inspect-prefab","target":"$b"},
  {"op":"list"},
  {"op":"set-transform","target":"$b","value":{"location":[4,5,6]}},
  {"op":"rename-actor","target":"$a","label":"Shared"},
  {"op":"rename-actor","target":"$b","label":"Local"},
  {"op":"apply-prefab-override","target":"$a","name":"DebugLabel"},
  {"op":"inspect-prefab","target":"$a"},
  {"op":"inspect-prefab","target":"$b"},
  {"op":"undo"},
  {"op":"inspect-prefab","target":"$a"},
  {"op":"inspect-prefab","target":"$b"},
  {"op":"redo"},
  {"op":"revert-prefab-override","target":"$b","name":"DebugLabel"},
  {"op":"list"},
  {"op":"inspect-prefab","target":"$b"},
  {"op":"undo"},
  {"op":"redo"},
  {"op":"save-as","path":"asset://Game/PrefabScene.antscene"}
]}]=])
expect_number(3 state actorCount)
expect_bool(OFF state dirty)
expect(Prefab results 3 assets 0 type)
expect_number(2 results 13 revision)
expect_length(0 results 13 overrides)
expect_number(2 results 14 revision)
expect_length(2 results 14 overrides)
expect_number(1 results 16 revision)
expect_length(1 results 16 overrides)
expect_number(1 results 17 revision)
expect_length(2 results 17 overrides)
expect(Shared results 20 actors 1 label)
expect(Shared results 20 actors 2 label)
expect_length(1 results 21 overrides)

string(JSON a GET "${response}" results 4 id)
string(JSON b GET "${response}" results 6 id)
string(JSON root_a GET "${response}" results 8 actors 1 root)
string(JSON root_b GET "${response}" results 8 actors 2 root)
string(JSON child_a GET "${response}" results 8 actors 1 components 1 id)
string(JSON child_b GET "${response}" results 8 actors 2 components 1 id)
expect("${root_a}" results 8 actors 1 components 1 parent)
expect("${root_b}" results 8 actors 2 components 1 parent)
string(JSON map_a GET "${response}" results 5 mapping)
string(JSON map_b GET "${response}" results 7 mapping)

file(READ "${prefab}" template)
file(READ "${scene}" saved)
string(JSON template_actor GET "${template}" Template Actors 0 Id)
string(JSON template_root GET "${template}" Template Actors 0 RootComponent)
string(JSON template_child GET "${template}" Template Actors 0 Components 1 Id)
foreach(kind IN ITEMS actor root child)
  string(JSON placed_a GET "${map_a}" "${template_${kind}}")
  string(JSON placed_b GET "${map_b}" "${template_${kind}}")
  if(placed_a STREQUAL placed_b OR placed_a STREQUAL template_${kind} OR placed_b STREQUAL template_${kind})
    message(FATAL_ERROR "Prefab ${kind} identities were reused")
  endif()
endforeach()

commands(0 [=[{"commands":[
  {"op":"open","path":"asset://Game/PrefabScene.antscene"},
  {"op":"inspect-prefab","target":"@a@"},
  {"op":"inspect-prefab","target":"@b@"},
  {"op":"inspect","target":"@root_b@"},
  {"op":"save"},
  {"op":"reopen"}
]}]=])
expect_number(2 results 1 revision)
expect("${a}" results 1 mapping "${template_actor}")
expect("${root_a}" results 1 mapping "${template_root}")
expect("${child_a}" results 1 mapping "${template_child}")
expect("${b}" results 2 mapping "${template_actor}")
expect("${root_b}" results 2 mapping "${template_root}")
expect("${child_b}" results 2 mapping "${template_child}")
expect_override_location(3)
file(READ "${scene}" reopened)
if(NOT saved STREQUAL reopened)
  message(FATAL_ERROR "Save/open/save changed the canonical scene encoding")
endif()

# An independently updated template migrates unmodified defaults on refresh while
# preserving an explicitly overridden transform and all surviving placed identities.
string(JSON update SET "${template}" Revision 3)
string(JSON update SET "${update}" Template Actors 0 Properties 0 Value "\"Refreshed\"")
file(WRITE "${prefab}" "${update}")
commands(0 [=[{"commands":[
  {"op":"open","path":"asset://Game/PrefabScene.antscene"},
  {"op":"refresh-prefab","target":"@a@"},
  {"op":"refresh-prefab","target":"@b@"},
  {"op":"list"},
  {"op":"inspect","target":"@root_b@"},
  {"op":"undo"},
  {"op":"inspect-prefab","target":"@b@"},
  {"op":"redo"},
  {"op":"save"}
]}]=])
expect_number(3 results 1 revision)
expect_number(3 results 2 revision)
expect(Refreshed results 3 actors 1 label)
expect(Refreshed results 3 actors 2 label)
expect_override_location(4)
expect_number(2 results 6 revision)

# A malformed mapping or missing prefab fails before changing the open document.
string(JSON corrupt SET "${saved}" PrefabInstances 0 Mapping "${template_root}" "\"${a}\"")
file(WRITE "${run}/Content/Corrupt.antscene" "${corrupt}")
commands(4 [=[{"commands":[
  {"op":"create-actor","label":"Witness"},
  {"op":"open","path":"asset://Game/Corrupt.antscene","discard":true}
]}]=])
expect_number(1 state actorCount)
expect_bool(ON state dirty)
expect_bool(ON state canUndo)
file(RENAME "${prefab}" "${prefab}.missing")
commands(4 [=[{"commands":[
  {"op":"create-actor","label":"Witness"},
  {"op":"open","path":"asset://Game/PrefabScene.antscene","discard":true}
]}]=])
expect_number(1 state actorCount)
expect_bool(ON state canUndo)
file(RENAME "${prefab}.missing" "${prefab}")

string(JSON unsupported SET "${template}" FileVersion 99)
file(WRITE "${prefab}" "${unsupported}")
commands(4 [=[{"commands":[
  {"op":"create-actor","label":"Witness"},
  {"op":"open","path":"asset://Game/PrefabScene.antscene","discard":true}
]}]=])
expect_number(1 state actorCount)
string(JSON error GET "${response}" error message)
if(NOT error MATCHES "unsupported prefab FileVersion")
  message(FATAL_ERROR "Unsupported prefab was not diagnosed: ${response}")
endif()

# Version zero prefab and instance records load, and scene save rewrites the
# instance record to the current version while preserving its identities.
string(JSON legacy SET "${template}" FileVersion 0)
string(JSON legacy REMOVE "${legacy}" Revision)
file(WRITE "${prefab}" "${legacy}")
string(JSON scene_v0 SET "${saved}" PrefabInstances 0 FileVersion 0)
file(WRITE "${scene}" "${scene_v0}")
commands(0 [=[{"commands":[
  {"op":"open","path":"asset://Game/PrefabScene.antscene"},
  {"op":"inspect-prefab","target":"@a@"},
  {"op":"refresh-prefab","target":"@a@"},
  {"op":"inspect-prefab","target":"@b@"},
  {"op":"refresh-prefab","target":"@b@"},
  {"op":"save"}
]}]=])
expect_number(1 results 2 revision)
expect("${a}" results 2 mapping "${template_actor}")
expect_number(1 results 4 revision)
expect("${b}" results 4 mapping "${template_actor}")
file(READ "${scene}" migrated)
string(JSON version GET "${migrated}" PrefabInstances 0 FileVersion)
string(JSON version_type TYPE "${migrated}" PrefabInstances 0 FileVersion)
if(NOT version_type STREQUAL "NUMBER" OR NOT version EQUAL 1)
  message(FATAL_ERROR "Legacy prefab instance was not normalized on save")
endif()
