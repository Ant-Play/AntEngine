add_executable(AntSandbox
  src/Main.cpp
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
  Ant::Renderer
  Ant::Scene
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
    "\\[Display\\]\\[LogSandbox\\] AntEngine ${PROJECT_VERSION}\r?\n\\[Display\\]\\[LogSandbox\\] Vector3 dot: 32\r?\n${ANT_MEMORY_SUMMARY_OUTPUT_REGEX}"
  )

  add_test(NAME AntSandboxSmoke COMMAND AntSandbox --smoke)
  set_tests_properties(AntSandboxSmoke PROPERTIES
    PASS_REGULAR_EXPRESSION "${ANT_SANDBOX_SMOKE_OUTPUT_REGEX}"
  )

  if(WIN32)
    set(ANT_SANDBOX_RENDER_SMOKE_OUTPUT_REGEX
      "\\[Display\\]\\[LogFirstLightRenderer\\] Scene renderer built 2 static mesh draws\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] RHI adapter: .*\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Rendered first-light frame\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Rendered first-light frame\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Rendered first-light frame\r?\n${ANT_MEMORY_SUMMARY_OUTPUT_REGEX}"
    )
    set(ANT_SANDBOX_DEBUGUI_SMOKE_OUTPUT_REGEX
      "\\[Display\\]\\[LogFirstLightRenderer\\] Scene renderer built 2 static mesh draws\r?\n\\[Display\\]\\[LogDebugUI\\] DebugUI initialized\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] RHI adapter: .*\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Rendered first-light frame\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Rendered first-light frame\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Rendered first-light frame\r?\n\\[Display\\]\\[LogDebugUI\\] DebugUI shutdown\r?\n${ANT_MEMORY_SUMMARY_OUTPUT_REGEX}"
    )

    add_test(NAME AntSandboxRenderSmoke COMMAND AntSandbox --smoke-render)
    set_tests_properties(AntSandboxRenderSmoke PROPERTIES
      PASS_REGULAR_EXPRESSION "${ANT_SANDBOX_RENDER_SMOKE_OUTPUT_REGEX}"
    )

    add_test(NAME AntSandboxNullRHISmoke COMMAND AntSandbox --smoke-render --rhi=null)
    set_tests_properties(AntSandboxNullRHISmoke PROPERTIES
      PASS_REGULAR_EXPRESSION
        "\\[Display\\]\\[LogFirstLightRenderer\\] Scene renderer built 2 static mesh draws\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] RHI adapter: NullRHI\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Rendered first-light frame\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Rendered first-light frame\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Rendered first-light frame\r?\n${ANT_MEMORY_SUMMARY_OUTPUT_REGEX}"
    )

    add_test(NAME AntSandboxDebugUISmoke COMMAND AntSandbox --smoke-render --debug-ui)
    set_tests_properties(AntSandboxDebugUISmoke PROPERTIES
      PASS_REGULAR_EXPRESSION "${ANT_SANDBOX_DEBUGUI_SMOKE_OUTPUT_REGEX}"
    )

    add_test(NAME AntSandboxRenderStress COMMAND AntSandbox --stress-render)
  endif()
endif()
