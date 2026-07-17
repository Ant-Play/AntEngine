add_executable(AntEditor
  src/AntEditorDemoScene.h
  src/AntEditorListener.h
  src/AntEditorRunMode.h
  src/Main.cpp
)

if(MSVC)
  target_link_options(AntEditor PRIVATE
    /MANIFESTINPUT:${CMAKE_CURRENT_SOURCE_DIR}/AntEditor.manifest
  )
endif()

target_compile_definitions(AntEditor PRIVATE
  ANT_DEFAULT_PROJECT_FILE="${PROJECT_SOURCE_DIR}/tests/Fixtures/SampleProject/Sample.antproject"
)

target_link_libraries(AntEditor PRIVATE
  Ant::Application
  Ant::Asset
  Ant::Core
  Ant::DebugUI
  Ant::EditorCore
  Ant::NullRHI
  Ant::Project
  Ant::Renderer
  Ant::Scene
)

if(WIN32)
  target_link_libraries(AntEditor PRIVATE
    Ant::D3D12RHI
  )
endif()

ant_configure_target(AntEditor)

if(ANT_BUILD_TESTS)
  set(ANT_MEMORY_SUMMARY_OUTPUT_REGEX
    "\\[Display\\]\\[LogEngineLoop\\] Engine loop exited\r?\n\\[Display\\]\\[LogCore\\] Shutdown memory summary: live=[0-9]+ peak=[0-9]+ allocations=[0-9]+ frees=[0-9]+"
  )
  set(ANT_EDITOR_SMOKE_OUTPUT_REGEX
    "\\[Display\\]\\[LogAntEditor\\] AntEditor context created\r?\n\\[Display\\]\\[LogAntEditor\\] Log color demo: Display uses the default foreground\r?\n\\[Warning\\]\\[LogAntEditor\\] Log color demo: Warning should be yellow\r?\n\\[Error\\]\\[LogAntEditor\\] Log color demo: Error should be red\r?\n\\[Verbose\\]\\[LogAntEditor\\] Log color demo: Verbose should be muted gray\r?\n\\[VeryVerbose\\]\\[LogAntEditor\\] Log color demo: VeryVerbose should be muted gray\r?\n\\[Display\\]\\[LogAssetRegistry\\] Asset scan complete: project=SampleProject roots=1 scanned=4 registered=4 diagnostics=0 warnings=0 duplicates=0\r?\n\\[Display\\]\\[LogAntEditor\\] Project opened: SampleProject\r?\n\\[Display\\]\\[LogAntEditor\\] Asset Browser registry entries: 4 diagnostics=0\r?\n\\[Display\\]\\[LogAntEditor\\] AntEditor panels registered\r?\n\\[Display\\]\\[LogAntEditor\\] AntEditor shutdown complete\r?\n${ANT_MEMORY_SUMMARY_OUTPUT_REGEX}"
  )

  add_test(NAME AntEditorSmoke COMMAND AntEditor --smoke)
  set_tests_properties(AntEditorSmoke PROPERTIES
    PASS_REGULAR_EXPRESSION "${ANT_EDITOR_SMOKE_OUTPUT_REGEX}"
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
    NAME AntEditorMissingDemoAssets
    COMMAND "${CMAKE_COMMAND}"
      "-DANT_INVALID_PROJECT_EXECUTABLE=$<TARGET_FILE:AntEditor>"
      "-DANT_INVALID_PROJECT_ARGUMENT=--project=${PROJECT_SOURCE_DIR}/tests/Fixtures/MissingDemoAssetsProject/MissingDemoAssets.antproject"
      "-DANT_INVALID_PROJECT_DIAGNOSTIC=Failed to load editor demo mesh"
      -P "${CMAKE_CURRENT_BINARY_DIR}/VerifyInvalidProject.cmake"
  )

  if(WIN32)
    set(ANT_EDITOR_RENDER_SMOKE_OUTPUT_REGEX
      "\\[Display\\]\\[LogAntEditor\\] AntEditor context created\r?\n\\[Display\\]\\[LogAntEditor\\] Log color demo: Display uses the default foreground\r?\n\\[Warning\\]\\[LogAntEditor\\] Log color demo: Warning should be yellow\r?\n\\[Error\\]\\[LogAntEditor\\] Log color demo: Error should be red\r?\n\\[Verbose\\]\\[LogAntEditor\\] Log color demo: Verbose should be muted gray\r?\n\\[VeryVerbose\\]\\[LogAntEditor\\] Log color demo: VeryVerbose should be muted gray\r?\n\\[Display\\]\\[LogAssetRegistry\\] Asset scan complete: project=SampleProject roots=1 scanned=4 registered=4 diagnostics=0 warnings=0 duplicates=0\r?\n\\[Display\\]\\[LogAntEditor\\] Project opened: SampleProject\r?\n\\[Display\\]\\[LogAntEditor\\] Asset Browser registry entries: 4 diagnostics=0\r?\n\\[Display\\]\\[LogAntEditor\\] AntEditor panels registered\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Scene renderer built 2 static mesh draws\r?\n\\[Display\\]\\[LogDebugUI\\] DebugUI initialized\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] RHI adapter: .*\r?\n\\[Display\\]\\[LogDebugUI\\] DebugUI shutdown\r?\n\\[Display\\]\\[LogAntEditor\\] AntEditor shutdown complete\r?\n${ANT_MEMORY_SUMMARY_OUTPUT_REGEX}"
    )

    add_test(NAME AntEditorRenderSmoke COMMAND AntEditor --smoke-render)
    set_tests_properties(AntEditorRenderSmoke PROPERTIES
      PASS_REGULAR_EXPRESSION "${ANT_EDITOR_RENDER_SMOKE_OUTPUT_REGEX}"
    )

    add_test(NAME AntEditorNullRHISmoke COMMAND AntEditor --smoke-render --rhi=null)
    set_tests_properties(AntEditorNullRHISmoke PROPERTIES
      PASS_REGULAR_EXPRESSION
        "\\[Display\\]\\[LogAntEditor\\] AntEditor context created\r?\n\\[Display\\]\\[LogAntEditor\\] Log color demo: Display uses the default foreground\r?\n\\[Warning\\]\\[LogAntEditor\\] Log color demo: Warning should be yellow\r?\n\\[Error\\]\\[LogAntEditor\\] Log color demo: Error should be red\r?\n\\[Verbose\\]\\[LogAntEditor\\] Log color demo: Verbose should be muted gray\r?\n\\[VeryVerbose\\]\\[LogAntEditor\\] Log color demo: VeryVerbose should be muted gray\r?\n\\[Display\\]\\[LogAssetRegistry\\] Asset scan complete: project=SampleProject roots=1 scanned=4 registered=4 diagnostics=0 warnings=0 duplicates=0\r?\n\\[Display\\]\\[LogAntEditor\\] Project opened: SampleProject\r?\n\\[Display\\]\\[LogAntEditor\\] Asset Browser registry entries: 4 diagnostics=0\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Scene renderer built 2 static mesh draws\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] RHI adapter: NullRHI\r?\n\\[Display\\]\\[LogAntEditor\\] AntEditor shutdown complete\r?\n${ANT_MEMORY_SUMMARY_OUTPUT_REGEX}"
    )

    add_test(
      NAME AntEditorD3D12ResizeSmoke
      COMMAND AntEditor --smoke-resize --rhi=d3d12
    )
    set_tests_properties(AntEditorD3D12ResizeSmoke PROPERTIES
      PASS_REGULAR_EXPRESSION
        "ResizeSmokeResult program=AntEditor success=true suspended=2 resizes=1 presented=3"
    )
  endif()
endif()
