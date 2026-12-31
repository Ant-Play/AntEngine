add_executable(AntEditor
  src/AntEditorDemoScene.h
  src/AntEditorListener.h
  src/AntEditorMaterialInstanceCommands.cpp
  src/AntEditorMaterialInstanceCommands.h
  src/AntEditorRunMode.h
  src/AntEditorSceneCommands.cpp
  src/AntEditorSceneCommands.h
  src/AntEditorScenePlayback.h
  src/AntEditorStageCommands.h
  src/AntEditorCommandValues.cpp
  src/AntEditorCommandValues.h
  src/Main.cpp
  ../AntRuntime/src/RuntimeFramePacer.cpp
  ../AntRuntime/src/RuntimeFramePacer.h
)

if(ANT_BUILD_TESTS)
  target_compile_definitions(AntEditor PRIVATE
    ANT_EDITOR_SMOKE_PROJECT="${PROJECT_SOURCE_DIR}/tests/Fixtures/SampleProject/Sample.antproject"
  )
endif()

target_link_libraries(AntEditor PRIVATE
  Ant::Application
  Ant::Asset
  Ant::Core
  Ant::DebugUI
  Ant::EditorCore
  Ant::GameFramework
  Ant::NullRHI
  Ant::Project
  Ant::ProjectShaderCompiler
  Ant::Renderer
  Ant::Scene
  Ant::Script
)

add_custom_target(AntEditorRuntimeTools
  COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:AntEditor>"
  COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    "$<TARGET_FILE:AntCook>" "$<TARGET_FILE:AntRuntime>" "$<TARGET_FILE_DIR:AntEditor>"
  DEPENDS AntCook AntRuntime
  VERBATIM
)
add_dependencies(AntEditor AntEditorRuntimeTools)

if(WIN32)
  target_sources(AntEditor PRIVATE "${PROJECT_SOURCE_DIR}/programs/Common/BgraPpmCapture.h")
  target_link_libraries(AntEditor PRIVATE
    Ant::D3D12RHI
  )
endif()

ant_configure_program(AntEditor)

# The templates travel with the editor. A generated project uses its own editable copy.
add_custom_target(AntEditorGameTemplates
  COMMAND "${CMAKE_COMMAND}" -E copy_directory_if_different
    "${PROJECT_SOURCE_DIR}/Templates/Games" "$<TARGET_FILE_DIR:AntEditor>/Templates/Games"
  VERBATIM)
add_dependencies(AntEditor AntEditorGameTemplates)
ant_stage_managed_authoring_sdk(AntEditor)
if(WIN32)
  ant_stage_builtin_shaders(AntEditor)
endif()

if(ANT_BUILD_TESTS)
  set(ANT_MEMORY_SUMMARY_OUTPUT_REGEX
    "\\[Display\\]\\[LogEngineLoop\\] Engine loop exited\r?\n\\[Display\\]\\[LogCore\\] Shutdown memory summary: live=[0-9]+ peak=[0-9]+ allocations=[0-9]+ frees=[0-9]+"
  )
  set(ANT_EDITOR_SMOKE_OUTPUT_REGEX
    "\\[Display\\]\\[LogAntEditor\\] Scene document opened: Startup\\.antscene actors=1\r?\n\\[Display\\]\\[LogAntEditor\\] AntEditor panels registered\r?\n\\[Display\\]\\[LogAntEditor\\] AntEditor shutdown complete\r?\n${ANT_MEMORY_SUMMARY_OUTPUT_REGEX}"
  )

  add_test(NAME AntEditorSmoke COMMAND AntEditor --smoke)
  set_tests_properties(AntEditorSmoke PROPERTIES
    PASS_REGULAR_EXPRESSION "${ANT_EDITOR_SMOKE_OUTPUT_REGEX}"
    FAIL_REGULAR_EXPRESSION "\\[Fatal\\];\\[Error\\]"
  )

  file(GENERATE
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/VerifyInvalidProject.cmake"
    CONTENT [=[
execute_process(
  COMMAND "${ANT_INVALID_PROJECT_EXECUTABLE}" "--smoke" "${ANT_INVALID_PROJECT_ARGUMENT}"
  RESULT_VARIABLE result
  OUTPUT_VARIABLE output
  ERROR_VARIABLE error
)
string(CONCAT output "${output}" "${error}")
if(NOT "${result}" STREQUAL "11")
  message(FATAL_ERROR "Expected exit code 11, got '${result}'\n${output}")
endif()
if(NOT output MATCHES "${ANT_INVALID_PROJECT_DIAGNOSTIC}")
  message(FATAL_ERROR "Expected diagnostic was not found\n${output}")
endif()
]=]
  )
  add_test(
    NAME AntEditorInvalidProject
    COMMAND "${CMAKE_COMMAND}"
      "-DANT_INVALID_PROJECT_EXECUTABLE=$<TARGET_FILE:AntEditor>"
      "-DANT_INVALID_PROJECT_ARGUMENT=--project=MissingProject.antproject"
      "-DANT_INVALID_PROJECT_DIAGNOSTIC=Failed to open project"
      -P "${CMAKE_CURRENT_BINARY_DIR}/VerifyInvalidProject.cmake"
  )

  add_test(
    NAME AntEditorMissingProjectValue
    COMMAND "${CMAKE_COMMAND}"
      "-DANT_INVALID_PROJECT_EXECUTABLE=$<TARGET_FILE:AntEditor>"
      "-DANT_INVALID_PROJECT_ARGUMENT=--project"
      "-DANT_INVALID_PROJECT_DIAGNOSTIC=Failed to open project"
      -P "${CMAKE_CURRENT_BINARY_DIR}/VerifyInvalidProject.cmake"
  )

  add_test(
    NAME AntEditorInvalidContentRoot
    COMMAND "${CMAKE_COMMAND}"
      "-DANT_INVALID_PROJECT_EXECUTABLE=$<TARGET_FILE:AntEditor>"
      "-DANT_INVALID_PROJECT_ARGUMENT=--project=${PROJECT_SOURCE_DIR}/tests/Fixtures/InvalidContentRootProject/BrokenContentRoot.antproject"
      "-DANT_INVALID_PROJECT_DIAGNOSTIC=content root does not exist"
      -P "${CMAKE_CURRENT_BINARY_DIR}/VerifyInvalidProject.cmake"
  )

  add_test(
    NAME AntEditorMissingStartupScene
    COMMAND "${CMAKE_COMMAND}"
      "-DANT_INVALID_PROJECT_EXECUTABLE=$<TARGET_FILE:AntEditor>"
      "-DANT_INVALID_PROJECT_ARGUMENT=--project=${PROJECT_SOURCE_DIR}/tests/Fixtures/MissingDemoAssetsProject/MissingDemoAssets.antproject"
      "-DANT_INVALID_PROJECT_DIAGNOSTIC=Failed to open startup scene"
      -P "${CMAKE_CURRENT_BINARY_DIR}/VerifyInvalidProject.cmake"
  )

  add_test(NAME AntEditorSceneCommands
    COMMAND "${CMAKE_COMMAND}"
      "-DEDITOR=$<TARGET_FILE:AntEditor>"
      "-DSAMPLE_PROJECT=${PROJECT_SOURCE_DIR}/tests/Fixtures/SampleProject"
      "-DSCRATCH=${CMAKE_CURRENT_BINARY_DIR}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/VerifySceneCommands.cmake")

  add_test(NAME AntEditorPrefabCommands
    COMMAND "${CMAKE_COMMAND}"
      "-DEDITOR=$<TARGET_FILE:AntEditor>"
      "-DSCRATCH=${CMAKE_CURRENT_BINARY_DIR}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/VerifyPrefabCommands.cmake")

  add_test(NAME AntEditorAuthoringV2
    COMMAND "${CMAKE_COMMAND}"
      "-DEDITOR=$<TARGET_FILE:AntEditor>"
      "-DCOOK=$<TARGET_FILE:AntCook>"
      "-DRUNTIME_NAME=$<TARGET_FILE_NAME:AntRuntime>"
      "-DSCRATCH=${CMAKE_CURRENT_BINARY_DIR}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/VerifyAuthoringV2.cmake")
  set_tests_properties(AntEditorAuthoringV2 PROPERTIES TIMEOUT 120)

  if(WIN32)
    find_program(ANT_EDITOR_DOTNET_SDK dotnet)
    if(ANT_EDITOR_DOTNET_SDK)
      add_test(NAME AntEditorViewportManagedPlay
        COMMAND "${CMAKE_COMMAND}"
          "-DEDITOR=$<TARGET_FILE:AntEditor>"
          "-DSAMPLE=${PROJECT_SOURCE_DIR}/Samples/RepairStation"
          "-DSCRATCH=${CMAKE_CURRENT_BINARY_DIR}"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/VerifyViewportManagedPlay.cmake")
      set_tests_properties(AntEditorViewportManagedPlay PROPERTIES TIMEOUT 180)
      add_test(NAME AntEditorManagedComponentAuthoring
        COMMAND "${CMAKE_COMMAND}"
          "-DEDITOR=$<TARGET_FILE:AntEditor>"
          "-DCOOK=$<TARGET_FILE:AntCook>"
          "-DFIXTURE=${PROJECT_SOURCE_DIR}/tests/Fixtures/SampleProject"
          "-DSCRATCH=${CMAKE_CURRENT_BINARY_DIR}"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/VerifyManagedComponentAuthoring.cmake")
      set_tests_properties(AntEditorManagedComponentAuthoring PROPERTIES TIMEOUT 220)
    endif()
    add_test(NAME AntEditorSavedScenePlay
      COMMAND "${CMAKE_COMMAND}"
        "-DEDITOR=$<TARGET_FILE:AntEditor>"
        "-DSAMPLE_PROJECT=${PROJECT_SOURCE_DIR}/tests/Fixtures/SampleProject"
        "-DSCRATCH=${CMAKE_CURRENT_BINARY_DIR}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/VerifyScenePlayback.cmake")
    set_tests_properties(AntEditorSavedScenePlay PROPERTIES TIMEOUT 60)

    foreach(backend IN ITEMS d3d12 null)
      add_test(NAME AntEditorAuthoredSceneRender_${backend}
        COMMAND "${CMAKE_COMMAND}"
          "-DEDITOR=$<TARGET_FILE:AntEditor>"
          "-DSAMPLE_PROJECT=${PROJECT_SOURCE_DIR}/tests/Fixtures/SampleProject"
          "-DSCRATCH=${CMAKE_CURRENT_BINARY_DIR}"
          "-DRENDER_RHI=${backend}"
          -P "${CMAKE_CURRENT_SOURCE_DIR}/VerifySceneCommands.cmake")
    endforeach()

    foreach(smoke_failure_stage IN ITEMS
        sync-world
        viewport-allocation
        graph-execution
        submit)
      string(REPLACE "-" "_" smoke_failure_test_suffix "${smoke_failure_stage}")
      add_test(
        NAME AntEditorRenderFailure_${smoke_failure_test_suffix}
        COMMAND "${CMAKE_COMMAND}"
          "-DANT_SMOKE_EXECUTABLE=$<TARGET_FILE:AntEditor>"
          "-DANT_SMOKE_PROGRAM=AntEditor"
          "-DANT_SMOKE_FAILURE_STAGE=${smoke_failure_stage}"
          -P "${PROJECT_SOURCE_DIR}/cmake/VerifyRenderSmokeFailure.cmake"
      )
    endforeach()

    add_test(
      NAME AntEditorRenderSmoke
      COMMAND "${CMAKE_COMMAND}"
        "-DANT_SMOKE_EXECUTABLE=$<TARGET_FILE:AntEditor>"
        "-DANT_SMOKE_PROGRAM=AntEditor"
        "-DANT_SMOKE_MODE=render"
        "-DANT_SMOKE_RHI=d3d12"
        "-DANT_SMOKE_VALIDATION_REQUIRED=ON"
        "-DANT_SMOKE_EXPECTED_FRAMES=3"
        "-DANT_SMOKE_EXPECTED_PRESENTED=3"
        "-DANT_SMOKE_EXPECTED_DRAWS=9"
        "-DANT_SMOKE_EXPECTED_PASSES=9"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyRenderSmoke.cmake"
    )

    add_test(NAME AntEditorProjectBrowserSmoke
      COMMAND AntEditor --render-hidden --max-frames 5 --rhi=d3d12)
    set_tests_properties(AntEditorProjectBrowserSmoke PROPERTIES
      PASS_REGULAR_EXPRESSION "AntEditor project browser ready"
      FAIL_REGULAR_EXPRESSION "Project opened:|Engine loop failed|Failed to open project"
      TIMEOUT 60)
    add_test(NAME AntEditorProjectActivationSmoke
      COMMAND AntEditor --render-hidden --max-frames 8 --rhi=d3d12
        "--smoke-open-project=${PROJECT_SOURCE_DIR}/tests/Fixtures/SampleProject/Sample.antproject")
    set_tests_properties(AntEditorProjectActivationSmoke PROPERTIES
      PASS_REGULAR_EXPRESSION "Project scene rendered frames=7 presented=7"
      FAIL_REGULAR_EXPRESSION "Engine loop failed|Failed to open project"
      TIMEOUT 60)

    add_test(
      NAME AntEditorNullRHISmoke
      COMMAND "${CMAKE_COMMAND}"
        "-DANT_SMOKE_EXECUTABLE=$<TARGET_FILE:AntEditor>"
        "-DANT_SMOKE_PROGRAM=AntEditor"
        "-DANT_SMOKE_MODE=render"
        "-DANT_SMOKE_RHI=null"
        "-DANT_SMOKE_VALIDATION_REQUIRED=OFF"
        "-DANT_SMOKE_EXPECTED_FRAMES=3"
        "-DANT_SMOKE_EXPECTED_PRESENTED=3"
        "-DANT_SMOKE_EXPECTED_DRAWS=6"
        "-DANT_SMOKE_EXPECTED_PASSES=3"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyRenderSmoke.cmake"
    )

    add_test(
      NAME AntEditorD3D12ResizeSmoke
      COMMAND "${CMAKE_COMMAND}"
        "-DANT_SMOKE_EXECUTABLE=$<TARGET_FILE:AntEditor>"
        "-DANT_SMOKE_PROGRAM=AntEditor"
        "-DANT_SMOKE_MODE=resize"
        "-DANT_SMOKE_RHI=d3d12"
        "-DANT_SMOKE_VALIDATION_REQUIRED=ON"
        "-DANT_SMOKE_MAX_FRAMES=6"
        "-DANT_SMOKE_EXPECTED_FRAMES=4"
        "-DANT_SMOKE_EXPECTED_PRESENTED=4"
        "-DANT_SMOKE_EXPECTED_DRAWS=12"
        "-DANT_SMOKE_EXPECTED_PASSES=12"
        "-DANT_SMOKE_EXPECTED_SUSPENDED=2"
        "-DANT_SMOKE_EXPECTED_APPLIED=2"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyRenderSmoke.cmake"
    )
  endif()
endif()
