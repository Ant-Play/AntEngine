add_library(AntScript STATIC
  Public/ManagedScriptBackend.h
  Public/ScriptBackend.h
  Public/ScriptComponent.h
  Public/ScriptContext.h
  Public/ScriptProgram.h
  Public/ScriptReflection.h
  Private/ScriptComponent.cpp
  Private/ManagedScriptBackend.cpp
  Private/ScriptContext.cpp
  Private/ScriptProgram.cpp
  Private/ScriptReflection.cpp
  Private/TestSupport/ScriptComponentTestAccess.h
)

add_library(Ant::Script ALIAS AntScript)

target_include_directories(AntScript
  PUBLIC
    Public
  PRIVATE
    Private
)

target_link_libraries(AntScript PUBLIC
  Ant::Asset
  Ant::Core
  Ant::Reflection
  Ant::Scene
)

ant_configure_target(AntScript)
