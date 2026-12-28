add_executable(AntStreamProbe PackageStreamProbe.cpp)
target_link_libraries(AntStreamProbe PRIVATE Ant::GameFramework)
ant_configure_target(AntStreamProbe)
if(WIN32 AND Python3_Interpreter_FOUND)
  add_test(NAME AntStreamingCook1000 COMMAND "${Python3_EXECUTABLE}"
    "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyStreamingCook.py"
    --cook "$<TARGET_FILE:AntCook>" --probe "$<TARGET_FILE:AntStreamProbe>"
    --gallery "${PROJECT_SOURCE_DIR}/Samples/Phase2Gallery"
    --evidence "${CMAKE_CURRENT_BINARY_DIR}/stream-proof/$<CONFIG>")
  set_tests_properties(AntStreamingCook1000 PROPERTIES TIMEOUT 420)
  find_program(ANT_TEST_DOTNET dotnet)
  if(ANT_TEST_DOTNET)
    execute_process(COMMAND "${ANT_TEST_DOTNET}" --list-sdks OUTPUT_VARIABLE ant_installed_sdks)
    if(ant_installed_sdks MATCHES "(^|[\r\n])10\\.")
      add_test(NAME AntM31ManagedShaderPatch COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyM31ManagedPatch.py"
        --cook "$<TARGET_FILE:AntCook>" --editor "$<TARGET_FILE:AntEditor>"
        --gallery "${PROJECT_SOURCE_DIR}/Samples/Phase2Gallery"
        --evidence "${CMAKE_CURRENT_BINARY_DIR}/m31-patch/$<CONFIG>")
      set_tests_properties(AntM31ManagedShaderPatch PROPERTIES TIMEOUT 480)
      add_test(NAME AntRepairStationPlayable COMMAND "${Python3_EXECUTABLE}"
        "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyRepairStationPackage.py"
        --sample "${PROJECT_SOURCE_DIR}/Samples/RepairStation" --cook "$<TARGET_FILE:AntCook>"
        --route-generator "${PROJECT_SOURCE_DIR}/tests/Integration/MakeStationExploration.py"
        --evidence "${CMAKE_CURRENT_BINARY_DIR}/station/$<CONFIG>")
      set_tests_properties(AntRepairStationPlayable PROPERTIES TIMEOUT 360)
      add_test(NAME AntM27LegacyDoor COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyM27Door.py"
        --editor "$<TARGET_FILE:AntEditor>" --cook "$<TARGET_FILE:AntCook>"
        --sample "${PROJECT_SOURCE_DIR}/Samples/RepairStation"
        --work "${CMAKE_CURRENT_BINARY_DIR}/m27-door/$<CONFIG>")
      add_test(NAME AntM27SortingRoom COMMAND "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/tests/Integration/VerifyM27SortingRoom.py"
        --editor "$<TARGET_FILE:AntEditor>" --cook "$<TARGET_FILE:AntCook>"
        --evidence "${CMAKE_CURRENT_BINARY_DIR}/m27-sorting/$<CONFIG>")
      set_tests_properties(AntM27LegacyDoor AntM27SortingRoom PROPERTIES TIMEOUT 480)
    endif()
  endif()
endif()
