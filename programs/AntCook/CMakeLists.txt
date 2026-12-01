add_executable(AntCook src/Main.cpp src/CookReportRollback.h src/ScriptCompiler.cpp src/ScriptCompiler.h)
target_link_libraries(AntCook PRIVATE Ant::GameFramework Ant::Project Ant::RenderCore)
set_target_properties(AntCook PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${PROJECT_BINARY_DIR}/RuntimeTools")
add_dependencies(AntCook AntRuntime)
ant_configure_program(AntCook)

if(ANT_BUILD_TESTS)
  if(WIN32)
    add_executable(AntCookReportRollbackTests
      src/CookReportRollbackTests.cpp
      "${PROJECT_SOURCE_DIR}/tests/TestSupport/CatchMain.cpp")
    target_link_libraries(AntCookReportRollbackTests PRIVATE Ant::Core Ant::Catch2)
    ant_configure_target(AntCookReportRollbackTests)
    add_test(NAME AntCookReportRollbackTests COMMAND AntCookReportRollbackTests)
  endif()
  add_test(NAME AntCookRelocatedStage
    COMMAND "${CMAKE_COMMAND}"
      "-DANT_COOK=$<TARGET_FILE:AntCook>"
      "-DANT_FIXTURE=${PROJECT_SOURCE_DIR}/tests/Fixtures/SampleProject"
      "-DANT_TEST_ROOT=${CMAKE_CURRENT_BINARY_DIR}"
      "-DANT_WINDOWS=${WIN32}"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/VerifyCookStage.cmake")
endif()
