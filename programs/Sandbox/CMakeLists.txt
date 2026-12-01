add_executable(AntSandbox
  src/Main.cpp
  src/SandboxDemoScene.h
  src/SandboxDynamicScene.h
  src/SandboxNormalProof.cpp
  src/SandboxNormalProof.h
  src/SandboxRunMode.h
)

target_link_libraries(AntSandbox PRIVATE
  Ant::Application
  Ant::Asset
  Ant::Core
  Ant::DebugUI
  Ant::ImGui
  Ant::NullRHI
  Ant::Project
  Ant::Renderer
  Ant::Scene
  Ant::Script
  Ant::Serialization
)

target_compile_definitions(AntSandbox PRIVATE
  ANT_DEFAULT_PROJECT_FILE="${PROJECT_SOURCE_DIR}/tests/Fixtures/SampleProject/Sample.antproject"
)

if(WIN32)
  target_link_libraries(AntSandbox PRIVATE
    Ant::D3D12RHI
  )
endif()

ant_configure_program(AntSandbox)
if(WIN32)
  ant_stage_builtin_shaders(AntSandbox)
endif()

if(ANT_BUILD_TESTS)
  set(ANT_MEMORY_SUMMARY_OUTPUT_REGEX
    "\\[Display\\]\\[LogEngineLoop\\] Engine loop exited\r?\n\\[Display\\]\\[LogCore\\] Shutdown memory summary: live=[0-9]+ peak=[0-9]+ allocations=[0-9]+ frees=[0-9]+"
  )
  set(ANT_SANDBOX_SMOKE_OUTPUT_REGEX
    "\\[Display\\]\\[LogSandbox\\] AntEngine ${PROJECT_VERSION}\r?\n\\[Display\\]\\[LogSandbox\\] Vector3 dot: 32\r?\n\\[Display\\]\\[LogAssetRegistry\\] Asset scan complete: project=SampleProject roots=1 scanned=4 registered=4 diagnostics=0 warnings=0 duplicates=0\r?\n\\[Display\\]\\[LogSandbox\\] Project opened: SampleProject\r?\n\\[Display\\]\\[LogSandbox\\] Asset registry scan completed: entries=4 diagnostics=0\r?\n${ANT_MEMORY_SUMMARY_OUTPUT_REGEX}"
  )

  add_test(NAME AntSandboxSmoke COMMAND AntSandbox --smoke)
  set_tests_properties(AntSandboxSmoke PROPERTIES
    PASS_REGULAR_EXPRESSION "${ANT_SANDBOX_SMOKE_OUTPUT_REGEX}"
    FAIL_REGULAR_EXPRESSION "\\[Fatal\\];\\[Error\\]"
  )

  file(GENERATE
    OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/VerifyInvalidProject.cmake"
    CONTENT [=[
if(NOT DEFINED ANT_INVALID_PROJECT_MODE)
  set(ANT_INVALID_PROJECT_MODE "--smoke")
endif()
set(invalid_project_arguments "${ANT_INVALID_PROJECT_MODE}")
if(DEFINED ANT_INVALID_PROJECT_RHI_ARGUMENT AND NOT "${ANT_INVALID_PROJECT_RHI_ARGUMENT}" STREQUAL "")
  list(APPEND invalid_project_arguments "${ANT_INVALID_PROJECT_RHI_ARGUMENT}")
endif()
list(APPEND invalid_project_arguments "${ANT_INVALID_PROJECT_ARGUMENT}")
execute_process(
  COMMAND "${ANT_INVALID_PROJECT_EXECUTABLE}" ${invalid_project_arguments}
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
    NAME AntSandboxInvalidProject
    COMMAND "${CMAKE_COMMAND}"
      "-DANT_INVALID_PROJECT_EXECUTABLE=$<TARGET_FILE:AntSandbox>"
      "-DANT_INVALID_PROJECT_ARGUMENT=--project=MissingProject.antproject"
      "-DANT_INVALID_PROJECT_DIAGNOSTIC=Failed to open project"
      -P "${CMAKE_CURRENT_BINARY_DIR}/VerifyInvalidProject.cmake"
  )

  add_test(
    NAME AntSandboxMissingProjectValue
    COMMAND "${CMAKE_COMMAND}"
      "-DANT_INVALID_PROJECT_EXECUTABLE=$<TARGET_FILE:AntSandbox>"
      "-DANT_INVALID_PROJECT_ARGUMENT=--project"
      "-DANT_INVALID_PROJECT_DIAGNOSTIC=Failed to open project"
      -P "${CMAKE_CURRENT_BINARY_DIR}/VerifyInvalidProject.cmake"
  )

  add_test(
    NAME AntSandboxInvalidContentRoot
    COMMAND "${CMAKE_COMMAND}"
      "-DANT_INVALID_PROJECT_EXECUTABLE=$<TARGET_FILE:AntSandbox>"
      "-DANT_INVALID_PROJECT_ARGUMENT=--project=${PROJECT_SOURCE_DIR}/tests/Fixtures/InvalidContentRootProject/BrokenContentRoot.antproject"
      "-DANT_INVALID_PROJECT_DIAGNOSTIC=content root does not exist"
      -P "${CMAKE_CURRENT_BINARY_DIR}/VerifyInvalidProject.cmake"
  )

  add_test(
    NAME AntSandboxMissingDemoAssets
    COMMAND "${CMAKE_COMMAND}"
      "-DANT_INVALID_PROJECT_EXECUTABLE=$<TARGET_FILE:AntSandbox>"
      "-DANT_INVALID_PROJECT_MODE=--smoke-render"
      "-DANT_INVALID_PROJECT_RHI_ARGUMENT=--rhi=null"
      "-DANT_INVALID_PROJECT_ARGUMENT=--project=${PROJECT_SOURCE_DIR}/tests/Fixtures/MissingDemoAssetsProject/MissingDemoAssets.antproject"
      "-DANT_INVALID_PROJECT_DIAGNOSTIC=Failed to build demo scene from project asset references"
      -P "${CMAKE_CURRENT_BINARY_DIR}/VerifyInvalidProject.cmake"
  )

  if(WIN32)
    foreach(smoke_failure_stage IN ITEMS
        sync-world
        viewport-allocation
        graph-execution
        submit)
      string(REPLACE "-" "_" smoke_failure_test_suffix "${smoke_failure_stage}")
      add_test(
        NAME AntSandboxRenderFailure_${smoke_failure_test_suffix}
        COMMAND "${CMAKE_COMMAND}"
          "-DANT_SMOKE_EXECUTABLE=$<TARGET_FILE:AntSandbox>"
          "-DANT_SMOKE_PROGRAM=AntSandbox"
          "-DANT_SMOKE_FAILURE_STAGE=${smoke_failure_stage}"
          -P "${PROJECT_SOURCE_DIR}/cmake/VerifyRenderSmokeFailure.cmake"
      )
    endforeach()

    add_test(
      NAME AntSandboxRenderSmoke
      COMMAND "${CMAKE_COMMAND}"
        "-DANT_SMOKE_EXECUTABLE=$<TARGET_FILE:AntSandbox>"
        "-DANT_SMOKE_PROGRAM=AntSandbox"
        "-DANT_SMOKE_MODE=render"
        "-DANT_SMOKE_RHI=d3d12"
        "-DANT_SMOKE_VALIDATION_REQUIRED=ON"
        "-DANT_SMOKE_EXPECTED_FRAMES=3"
        "-DANT_SMOKE_EXPECTED_PRESENTED=3"
        "-DANT_SMOKE_EXPECTED_DRAWS=6"
        "-DANT_SMOKE_EXPECTED_PASSES=3"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyRenderSmoke.cmake"
    )

    add_test(
      NAME AntSandboxNullRHISmoke
      COMMAND "${CMAKE_COMMAND}"
        "-DANT_SMOKE_EXECUTABLE=$<TARGET_FILE:AntSandbox>"
        "-DANT_SMOKE_PROGRAM=AntSandbox"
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
      NAME AntSandboxDebugUISmoke
      COMMAND "${CMAKE_COMMAND}"
        "-DANT_SMOKE_EXECUTABLE=$<TARGET_FILE:AntSandbox>"
        "-DANT_SMOKE_PROGRAM=AntSandbox"
        "-DANT_SMOKE_MODE=render"
        "-DANT_SMOKE_RHI=d3d12"
        "-DANT_SMOKE_VALIDATION_REQUIRED=ON"
        "-DANT_SMOKE_EXTRA_ARGUMENT=--debug-ui"
        "-DANT_SMOKE_EXPECTED_FRAMES=3"
        "-DANT_SMOKE_EXPECTED_PRESENTED=3"
        "-DANT_SMOKE_EXPECTED_DRAWS=6"
        "-DANT_SMOKE_EXPECTED_PASSES=6"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyRenderSmoke.cmake"
    )

    add_test(NAME AntSandboxRenderStress COMMAND AntSandbox --stress-render)

    file(GENERATE
      OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/VerifyNormalProof.cmake"
      CONTENT [=[
execute_process(
  COMMAND "${ANT_NORMAL_PROOF_EXECUTABLE}"
    --smoke-normal-proof
    --rhi=d3d12
    "--capture=${ANT_NORMAL_PROOF_CAPTURE}"
  RESULT_VARIABLE result
  OUTPUT_VARIABLE output
  ERROR_VARIABLE error
)
string(CONCAT output "${output}" "${error}")
if(NOT "${result}" STREQUAL "0")
  message(FATAL_ERROR "Normal proof exited with '${result}'\n${output}")
endif()
if(NOT output MATCHES "NormalProofResult program=AntSandbox success=true samples=4 tolerance=0.02")
  message(FATAL_ERROR "Normal proof success record was not found\n${output}")
endif()
if(output MATCHES "NormalProofResult program=AntSandbox success=false")
  message(FATAL_ERROR "Normal proof emitted a failure record\n${output}")
endif()
if(NOT EXISTS "${ANT_NORMAL_PROOF_CAPTURE}")
  message(FATAL_ERROR "Normal proof capture was not written\n${output}")
endif()
get_filename_component(output_directory "${ANT_NORMAL_PROOF_CAPTURE}" DIRECTORY)
set(metrics_path "${output_directory}/nonuniform-normal-metrics.txt")
if(NOT EXISTS "${metrics_path}")
  message(FATAL_ERROR "Normal proof metrics were not written\n${output}")
endif()
file(READ "${metrics_path}" metrics)
if(NOT metrics MATCHES "encoding=world-normal-rgb-snorm" OR NOT metrics MATCHES "success=true")
  message(FATAL_ERROR "Normal proof metrics did not pass\n${metrics}\n${output}")
endif()
message(STATUS "${output}")
]=]
    )
    add_test(
      NAME AntSandboxD3D12NormalProof
      COMMAND "${CMAKE_COMMAND}"
        "-DANT_NORMAL_PROOF_EXECUTABLE=$<TARGET_FILE:AntSandbox>"
        "-DANT_NORMAL_PROOF_CAPTURE=${CMAKE_CURRENT_BINARY_DIR}/normal-proof/$<CONFIG>/nonuniform-normal.ppm"
        -P "${CMAKE_CURRENT_BINARY_DIR}/VerifyNormalProof.cmake"
    )

    add_test(
      NAME AntSandboxNullRHIResizeSmoke
      COMMAND "${CMAKE_COMMAND}"
        "-DANT_SMOKE_EXECUTABLE=$<TARGET_FILE:AntSandbox>"
        "-DANT_SMOKE_PROGRAM=AntSandbox"
        "-DANT_SMOKE_MODE=resize"
        "-DANT_SMOKE_RHI=null"
        "-DANT_SMOKE_VALIDATION_REQUIRED=OFF"
        "-DANT_SMOKE_MAX_FRAMES=6"
        "-DANT_SMOKE_EXPECTED_FRAMES=4"
        "-DANT_SMOKE_EXPECTED_PRESENTED=4"
        "-DANT_SMOKE_EXPECTED_DRAWS=8"
        "-DANT_SMOKE_EXPECTED_PASSES=4"
        "-DANT_SMOKE_EXPECTED_SUSPENDED=2"
        "-DANT_SMOKE_EXPECTED_APPLIED=2"
        -P "${PROJECT_SOURCE_DIR}/cmake/VerifyRenderSmoke.cmake"
    )
  endif()
endif()
