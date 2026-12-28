add_library(AntScript STATIC
  Public/ManagedComponent.h
  Public/ManagedScriptBackend.h
  Public/ScriptBackend.h
  Public/ScriptComponent.h
  Public/ScriptContext.h
  Public/ScriptProgram.h
  Public/ScriptReflection.h
  Private/ScriptComponent.cpp
  Private/ManagedComponent.cpp
  Private/ManagedComponentReflection.cpp
  Private/ManagedComponentReflection.h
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
  Ant::Serialization
)

ant_configure_target(AntScript)
