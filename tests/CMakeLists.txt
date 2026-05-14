add_executable(AntCoreTests
  Core/VersionTests.cpp
  TestSupport/TestMacros.h
)

target_include_directories(AntCoreTests PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(AntCoreTests PRIVATE
  Ant::Core
)

ant_configure_target(AntCoreTests)

add_test(NAME AntCoreTests COMMAND AntCoreTests)

add_executable(AntMathTests
  Math/VectorTests.cpp
  TestSupport/TestMacros.h
)

target_include_directories(AntMathTests PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}
)

target_link_libraries(AntMathTests PRIVATE
  Ant::Math
)

ant_configure_target(AntMathTests)

add_test(NAME AntMathTests COMMAND AntMathTests)
