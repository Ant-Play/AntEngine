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
  Ant::Renderer
  Ant::Scene
)

ant_configure_target(AntSandbox)

if(ANT_BUILD_TESTS)
  set(ANT_SANDBOX_SMOKE_OUTPUT_REGEX
    "\\[Display\\]\\[LogSandbox\\] AntEngine ${PROJECT_VERSION}\r?\n\\[Display\\]\\[LogSandbox\\] Vector3 dot: 32"
  )

  add_test(NAME AntSandboxSmoke COMMAND AntSandbox --smoke)
  set_tests_properties(AntSandboxSmoke PROPERTIES
    PASS_REGULAR_EXPRESSION "${ANT_SANDBOX_SMOKE_OUTPUT_REGEX}"
  )

  if(WIN32)
    set(ANT_SANDBOX_RENDER_SMOKE_OUTPUT_REGEX
      "\\[Display\\]\\[LogFirstLightRenderer\\] Scene renderer built 2 static mesh draws\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] D3D12 adapter: .*\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Rendered first-light frame\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Rendered first-light frame\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Rendered first-light frame"
    )
    set(ANT_SANDBOX_DEBUGUI_SMOKE_OUTPUT_REGEX
      "\\[Display\\]\\[LogFirstLightRenderer\\] Scene renderer built 2 static mesh draws\r?\n\\[Display\\]\\[LogDebugUI\\] DebugUI initialized\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] D3D12 adapter: .*\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Rendered first-light frame\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Rendered first-light frame\r?\n\\[Display\\]\\[LogFirstLightRenderer\\] Rendered first-light frame"
    )

    add_test(NAME AntSandboxRenderSmoke COMMAND AntSandbox --smoke-render)
    set_tests_properties(AntSandboxRenderSmoke PROPERTIES
      PASS_REGULAR_EXPRESSION "${ANT_SANDBOX_RENDER_SMOKE_OUTPUT_REGEX}"
    )

    add_test(NAME AntSandboxDebugUISmoke COMMAND AntSandbox --smoke-render --debug-ui)
    set_tests_properties(AntSandboxDebugUISmoke PROPERTIES
      PASS_REGULAR_EXPRESSION "${ANT_SANDBOX_DEBUGUI_SMOKE_OUTPUT_REGEX}"
    )

    add_test(NAME AntSandboxRenderStress COMMAND AntSandbox --stress-render)
  endif()
endif()
