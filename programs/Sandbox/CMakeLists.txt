add_executable(AntSandbox
  src/Main.cpp
  src/SandboxAssetImporter.h
  src/SandboxDemoScene.h
  src/SandboxDynamicScene.h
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

ant_configure_target(AntSandbox)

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
    set(ANT_SANDBOX_RENDER_SMOKE_OUTPUT_REGEX
      "\\[Display\\]\\[LogSandbox\\] Sandbox demo scene built from project asset references\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Scene renderer built 2 static mesh draws\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] RHI adapter: .*\r?\n${ANT_MEMORY_SUMMARY_OUTPUT_REGEX}"
    )
    set(ANT_SANDBOX_DEBUGUI_SMOKE_OUTPUT_REGEX
      "\\[Display\\]\\[LogSandbox\\] Sandbox demo scene built from project asset references\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Scene renderer built 2 static mesh draws\r?\n\\[Display\\]\\[LogDebugUI\\] DebugUI initialized\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] RHI adapter: .*\r?\n\\[Display\\]\\[LogDebugUI\\] DebugUI shutdown\r?\n${ANT_MEMORY_SUMMARY_OUTPUT_REGEX}"
    )

    add_test(NAME AntSandboxRenderSmoke COMMAND AntSandbox --smoke-render)
    set_tests_properties(AntSandboxRenderSmoke PROPERTIES
      PASS_REGULAR_EXPRESSION "${ANT_SANDBOX_RENDER_SMOKE_OUTPUT_REGEX}"
    )

    add_test(NAME AntSandboxNullRHISmoke COMMAND AntSandbox --smoke-render --rhi=null)
    set_tests_properties(AntSandboxNullRHISmoke PROPERTIES
      PASS_REGULAR_EXPRESSION
        "\\[Display\\]\\[LogSandbox\\] Sandbox demo scene built from project asset references\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Scene renderer built 2 static mesh draws\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] RHI adapter: NullRHI\r?\n${ANT_MEMORY_SUMMARY_OUTPUT_REGEX}"
    )

    add_test(NAME AntSandboxDebugUISmoke COMMAND AntSandbox --smoke-render --debug-ui)
    set_tests_properties(AntSandboxDebugUISmoke PROPERTIES
      PASS_REGULAR_EXPRESSION "${ANT_SANDBOX_DEBUGUI_SMOKE_OUTPUT_REGEX}"
    )

    add_test(NAME AntSandboxRenderStress COMMAND AntSandbox --stress-render)

    add_test(
      NAME AntSandboxNullRHIResizeSmoke
      COMMAND AntSandbox --smoke-resize --rhi=null
    )
    set_tests_properties(AntSandboxNullRHIResizeSmoke PROPERTIES
      PASS_REGULAR_EXPRESSION
        "ResizeSmokeResult program=AntSandbox success=true suspended=2 resizes=1 presented=3"
    )
  endif()
endif()
