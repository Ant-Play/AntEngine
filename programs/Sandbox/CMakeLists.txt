add_executable(AntSandbox
  src/Main.cpp
)

target_link_libraries(AntSandbox PRIVATE
  Ant::Core
  Ant::Math
)

ant_configure_target(AntSandbox)

if(ANT_BUILD_TESTS)
  set(ANT_SANDBOX_SMOKE_OUTPUT_REGEX
    "^AntEngine ${PROJECT_VERSION}\r?\nVector3 dot: 32\r?\n?$"
  )

  add_test(NAME AntSandboxSmoke COMMAND AntSandbox)
  set_tests_properties(AntSandboxSmoke PROPERTIES
    PASS_REGULAR_EXPRESSION "${ANT_SANDBOX_SMOKE_OUTPUT_REGEX}"
  )
endif()
