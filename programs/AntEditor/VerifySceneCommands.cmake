cmake_minimum_required(VERSION 3.26)

string(RANDOM LENGTH 16 ALPHABET 0123456789abcdef run_id)
set(run "${SCRATCH}/scene-commands-${run_id}")
file(MAKE_DIRECTORY "${run}")
file(COPY "${SAMPLE_PROJECT}/Content" DESTINATION "${run}")
set(project "${run}/Commands.antproject")
file(WRITE "${project}" [=[{"FileVersion":1,"Name":"Commands","ContentRoots":[{"Name":"Game","Path":"Content"}]}]=])

function(run_commands expected_code content)
  file(WRITE "${run}/commands.json" "${content}")
  execute_process(COMMAND "${EDITOR}" --project "${project}" --scene-commands "${run}/commands.json"
    WORKING_DIRECTORY "${run}" RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 60)
  if(NOT "${code}" STREQUAL "${expected_code}")
    message(FATAL_ERROR "Expected exit ${expected_code}, got ${code}\n${out}\n${err}\nProject: ${run}")
  endif()
  string(JSON ok GET "${out}" ok)
  string(JSON protocol GET "${out}" version)
  if(NOT protocol EQUAL 1)
    message(FATAL_ERROR "Unexpected command response version: ${protocol}")
  endif()
  if((expected_code EQUAL 0 AND NOT ok) OR (NOT expected_code EQUAL 0 AND ok))
    message(FATAL_ERROR "JSON outcome disagrees with exit code ${code}: ${out}")
  endif()
  set(response "${out}" PARENT_SCOPE)
endfunction()

function(expect expected)
  string(JSON actual GET "${response}" ${ARGN})
  if(NOT "${actual}" STREQUAL "${expected}")
    message(FATAL_ERROR "At [${ARGN}], expected '${expected}', got '${actual}': ${response}")
  endif()
endfunction()

function(expect_number expected)
  string(JSON actual GET "${response}" ${ARGN})
  if(NOT actual EQUAL expected)
    message(FATAL_ERROR "At [${ARGN}], expected ${expected}, got ${actual}: ${response}")
  endif()
endfunction()

function(smoke_scene expected_code pattern)
  execute_process(COMMAND "${EDITOR}" --smoke --project "${project}"
    WORKING_DIRECTORY "${run}" RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 40)
  if(NOT "${code}" STREQUAL "${expected_code}" OR NOT "${out}${err}" MATCHES "${pattern}")
    message(FATAL_ERROR "Scene startup expected exit ${expected_code} and /${pattern}/, got ${code}\n${out}\n${err}")
  endif()
endfunction()

if(DEFINED RENDER_RHI)
  run_commands(0 [=[{"commands":[
    {"op":"create-mesh-actor","asset":"asset://Game/Meshes/Triangle.antmesh","as":"center"},
    {"op":"duplicate-actor","target":"$center"},
    {"op":"set-transform","target":"$selected","value":{"location":[-0.5,0,0]}},
    {"op":"duplicate-actor","target":"$center"},
    {"op":"set-transform","target":"$selected","value":{"location":[0.5,0,0]}},
    {"op":"save-as","path":"Content/Scenes/ThreeMeshes.antscene"}]}]=])
  expect(3 state actorCount)
  expect(OFF state dirty)
  file(WRITE "${project}" [=[{"FileVersion":1,"Name":"Commands","ContentRoots":[{"Name":"Game","Path":"Content"}],"StartupScene":"asset://Game/Scenes/ThreeMeshes.antscene"}]=])
  set(render_args "--rhi=${RENDER_RHI}" --max-frames 3 --frame-report --render-hidden)
  set(expected_passes 3)
  set(expected_last_passes 1)
  set(expected_selection 0)
  if(RENDER_RHI STREQUAL "d3d12")
    list(APPEND render_args --rhi-validation=required)
    # The first frame creates the viewport target. The next two draw both mask and outline.
    set(expected_passes 10)
    set(expected_last_passes 4)
    set(expected_selection 2)
  endif()

  function(verify_meshes draws instanced_batches instanced_objects)
    execute_process(COMMAND "${EDITOR}" --project "${project}" ${render_args}
      WORKING_DIRECTORY "${run}" RESULT_VARIABLE code OUTPUT_VARIABLE out ERROR_VARIABLE err TIMEOUT 45)
    string(CONCAT log "${out}" "${err}")
    math(EXPR total "${draws}*3")
    if(NOT "${code}" STREQUAL "0" OR log MATCHES "\\[Fatal\\]|\\[Error\\]|D3D12 (ERROR|CORRUPTION)" OR
        NOT log MATCHES "Scene document opened: ThreeMeshes\\.antscene actors=3" OR
        NOT log MATCHES "Project scene rendered frames=3 presented=3 draws=${total} passes=${expected_passes}(\r?\n|$)")
      message(FATAL_ERROR "Failed to render ThreeMeshes on ${RENDER_RHI}, exit ${code}\n${log}\nProject: ${run}")
    endif()
    if(RENDER_RHI STREQUAL "d3d12" AND NOT log MATCHES "RHI validation required and available")
      message(FATAL_ERROR "D3D12 validation was not available\n${log}")
    endif()
    string(REGEX MATCH "AntRenderFrameReport ([^\r\n]+)" frame_record "${log}")
    if(NOT frame_record)
      message(FATAL_ERROR "The unlit authored scene did not publish a frame graph\n${log}")
    endif()
    set(frame_report "${CMAKE_MATCH_1}")
    foreach(field IN ITEMS primitives visible surfaceDraws surfaceTriangles instancedSurfaceDraws
        instancedSurfaceObjects shadowDraws postProcessDraws editorSelectionDraws)
      string(JSON ${field} GET "${frame_report}" "${field}")
    endforeach()
    string(JSON passes LENGTH "${frame_report}" graph passes)
    if(NOT primitives EQUAL 3 OR NOT visible EQUAL 3 OR NOT surfaceTriangles EQUAL 3 OR
       NOT surfaceDraws EQUAL draws OR NOT instancedSurfaceDraws EQUAL instanced_batches OR
       NOT instancedSurfaceObjects EQUAL instanced_objects OR NOT shadowDraws EQUAL 0 OR
       NOT postProcessDraws EQUAL 0 OR NOT editorSelectionDraws EQUAL expected_selection OR
       NOT passes EQUAL expected_last_passes)
      message(FATAL_ERROR "Unexpected submission, selection or lighting in ThreeMeshes\n${frame_report}")
    endif()
    if(RENDER_RHI STREQUAL "d3d12")
      string(JSON mask GET "${frame_report}" graph passes 1 name)
      string(JSON outline GET "${frame_report}" graph passes 2 name)
      if(NOT mask STREQUAL "Editor.SelectionMask" OR NOT outline STREQUAL "Editor.SelectionOutline")
        message(FATAL_ERROR "The selected object did not receive an outline after the direct color pass")
      endif()
    endif()
    message(STATUS "ThreeMeshes on ${RENDER_RHI}, 3 frames/presents, ${total} surface draws, ${expected_passes} passes")
  endfunction()

  # Default instancing shares one draw between the two unselected copies.
  verify_meshes(2 1 2)
  # Exercise the original three individual draw calls as a control.
  file(MAKE_DIRECTORY "${run}/Config")
  file(WRITE "${run}/Config/Rendering.json" [=[{"Version":1,"MeshInstancing":false}]=])
  verify_meshes(3 0 0)
  file(REMOVE_RECURSE "${run}")
  return()
endif()

smoke_scene(0 "Scene document opened: Untitled actors=0")
run_commands(2 [=[{"version":3,"commands":[{"op":"new"}]}]=])
expect(input error phase)
run_commands(0 [=[{"version":1,"commands":[]}]=])
expect(0 state actorCount)
run_commands(0 [=[{"commands":[
  {"op":"begin-transaction"},{"op":"create-actor","label":"First"},{"op":"create-actor","label":"Second"},
  {"op":"commit-transaction"},{"op":"undo"},{"op":"status"},{"op":"redo"},{"op":"status"},
  {"op":"begin-transaction"},{"op":"rename-actor","target":"$selected","label":"Discarded rename"},
  {"op":"cancel-transaction"},{"op":"list"}]}]=])
expect(0 results 5 state actorCount)
expect(2 results 7 state actorCount)
expect("Second" results 11 actors 1 label)
expect(OFF state transactionActive)
run_commands(4 [=[{"commands":[{"op":"begin-transaction"},{"op":"create-actor","label":"Incomplete"}]}]=])
expect("end-of-batch" error op)
expect(2 error index)
expect(ON transactionCanceled)
expect(0 state actorCount)
expect(OFF state dirty)

run_commands(0 [=[{"commands":[
  {"op":"status"},
  {"op":"create-actor","label":"Camera rig","as":"rig"},
  {"op":"set-transform","target":"$rig","value":{"location":[4,5,6]}},
  {"op":"add-component","target":"$rig","type":"CameraComponent","as":"camera"},
  {"op":"set-property","target":"$camera","name":"FieldOfViewYDegrees","value":72.5},
  {"op":"undo"},{"op":"redo"},{"op":"inspect","target":"$camera"},
  {"op":"create-mesh-actor","asset":"asset://Game/Meshes/Triangle.antmesh","as":"mesh"},
  {"op":"duplicate-actor","target":"$mesh","as":"copy"},{"op":"delete-actor","target":"$copy"},
  {"op":"save-as","path":"Content/Scenes/Authored.antscene"},{"op":"list"}]}]=])
expect(0 results 0 state actorCount)
expect_number(72.5 results 7 properties FieldOfViewYDegrees)
expect(2 state actorCount)
expect(OFF state dirty)
expect("Camera rig" results 12 actors 0 label)
string(JSON actor GET "${response}" results 1 id)
string(JSON camera GET "${response}" results 3 id)
string(JSON root GET "${response}" results 12 actors 0 root)
expect("${actor}" results 12 actors 0 id)
expect("${root}" results 12 actors 0 components 1 parent)
set(scene "${run}/Content/Scenes/Authored.antscene")
if(NOT EXISTS "${scene}" OR EXISTS "${run}/Content/Scenes/Authored.antmeta")
  message(FATAL_ERROR "A newly saved v2 scene must be one self-describing file")
endif()
file(READ "${scene}" authored_bytes)
string(JSON embedded_id GET "${authored_bytes}" SceneId)
string(JSON edited_id GET "${response}" state sceneId)
if(NOT embedded_id STREQUAL edited_id)
  message(FATAL_ERROR "Persisted scene identity differs from the document returned by Save As")
endif()

file(WRITE "${project}" [=[{"FileVersion":1,"Name":"Commands","ContentRoots":[{"Name":"Game","Path":"Content"}],"StartupScene":"asset://Game/Scenes/Authored.antscene"}]=])
smoke_scene(0 "Scene document opened: Authored.antscene actors=2")
set(readback [=[{"commands":[{"op":"inspect","target":"@camera@"},{"op":"inspect","target":"@root@"}]}]=])
string(CONFIGURE "${readback}" readback @ONLY)
run_commands(0 "${readback}")
expect("${embedded_id}" state sceneId)
expect_number(72.5 results 0 properties FieldOfViewYDegrees)
expect_number(4 results 1 properties RelativeTransform location 0)
expect_number(6 results 1 properties RelativeTransform location 2)

file(SHA256 "${scene}" before)
run_commands(4 [=[{"commands":[{"op":"create-actor","label":"Unsaved"},{"op":"reopen"},{"op":"save"}]}]=])
expect("command" error phase)
expect(1 error index)
expect("reopen" error op)
expect(ON state dirty)
expect(3 state actorCount)
string(JSON completed LENGTH "${response}" results)
if(NOT completed EQUAL 1)
  message(FATAL_ERROR "A command ran after the failed reopen")
endif()
file(SHA256 "${scene}" after)
if(NOT before STREQUAL after)
  message(FATAL_ERROR "Failed dirty replacement modified the saved scene")
endif()

run_commands(0 [=[{"commands":[{"op":"create-actor","label":"Discarded"},{"op":"reopen","discard":true}]}]=])
expect(OFF state dirty)
expect(2 state actorCount)
run_commands(0 [=[{"commands":[{"op":"create-actor","label":"Recovered actor"},{"op":"write-recovery"}]}]=])
run_commands(0 [=[{"commands":[{"op":"recover"},{"op":"status"},{"op":"save-as","path":"Content/Scenes/Recovered.antscene"}]}]=])
expect(3 results 1 state actorCount)
expect(ON results 1 state dirty)
expect(OFF state dirty)
file(SHA256 "${scene}" after_recovery)
if(NOT before STREQUAL after_recovery)
  message(FATAL_ERROR "Saving the recovered scene modified its source")
endif()
run_commands(4 [=[{"commands":[{"op":"set-transform","target":"$unknown","value":{"location":[1,2,3]}}]}]=])
expect(0 error index)
expect(OFF state dirty)
run_commands(2 "{")
expect(input error phase)
file(WRITE "${scene}" "{")
run_commands(3 [=[{"commands":[]}]=])
expect(startup error phase)
smoke_scene(11 "Failed to open startup scene")
file(REMOVE_RECURSE "${run}")
