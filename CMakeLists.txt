cmake_minimum_required(VERSION 3.26)

project(AntEngine
  VERSION 0.2.0
  DESCRIPTION "A personal C++20 game engine"
  LANGUAGES CXX
)

if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" AND CMAKE_GENERATOR MATCHES "^Ninja")
  include(cmake/AntNinjaShowIncludes.cmake)
endif()

option(ANT_BUILD_TESTS "Build AntEngine tests" ON)
set(ANT_MEMORY_TRACKING_MODE "AUTO" CACHE STRING "Memory tracking mode: AUTO, 0=off, 1=counters, 2=full")
set_property(CACHE ANT_MEMORY_TRACKING_MODE PROPERTY STRINGS AUTO 0 1 2)
if(NOT ANT_MEMORY_TRACKING_MODE MATCHES "^(AUTO|0|1|2)$")
  message(FATAL_ERROR "ANT_MEMORY_TRACKING_MODE must be AUTO, 0, 1, or 2")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set_property(GLOBAL PROPERTY USE_FOLDERS ON)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(AntCompilerOptions)

add_subdirectory(engine/Runtime/Core)
add_subdirectory(engine/Runtime/GeometryCore)
add_subdirectory(engine/Runtime/Reflection)
add_subdirectory(engine/Runtime/Asset)
add_subdirectory(engine/Runtime/Project)
add_subdirectory(engine/Runtime/Application)
add_subdirectory(engine/Runtime/Audio)
add_subdirectory(engine/Runtime/RHI)
add_subdirectory(engine/Runtime/RHI/Backends/NullRHI)
add_subdirectory(engine/Runtime/Scene)
add_subdirectory(engine/Runtime/Serialization)
add_subdirectory(engine/Tools/ContentImport)
add_subdirectory(engine/Runtime/Script)
add_subdirectory(third_party/JoltPhysics)
add_subdirectory(engine/Runtime/Physics)
add_subdirectory(engine/Runtime/GameFramework)
add_subdirectory(engine/Tools/GameBuild)
add_subdirectory(engine/Runtime/RenderCore)
add_subdirectory(engine/Tools/ProjectShaderCompiler)

if(WIN32)
  add_subdirectory(programs/AntShaderBuild)
  include(AntBuiltinShaderArtifacts)
  add_subdirectory(third_party/ImGui/v1.92.8)
  add_subdirectory(engine/Runtime/RHI/Backends/D3D12RHI)
endif()

add_subdirectory(engine/Runtime/DebugUI)
add_subdirectory(engine/Runtime/Renderer)
add_subdirectory(engine/Editor/AntEditor)

if(ANT_BUILD_TESTS)
  enable_testing()
  add_subdirectory(third_party/Catch2/v3.4.0)
endif()

add_subdirectory(programs/Sandbox)
add_subdirectory(programs/AntRuntime)
add_subdirectory(programs/AntCook)
add_subdirectory(programs/AntImport)
add_subdirectory(programs/AntEditor)
set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT AntSandbox)

if(ANT_BUILD_TESTS)
  add_subdirectory(tests)
endif()
