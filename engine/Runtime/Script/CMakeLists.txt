add_library(AntScript STATIC
  Public/ScriptBackend.h
  Public/ScriptComponent.h
  Public/ScriptContext.h
  Private/ScriptComponent.cpp
  Private/ScriptContext.cpp
)

add_library(Ant::Script ALIAS AntScript)

target_include_directories(AntScript
  PUBLIC
    Public
  PRIVATE
    Private
)

target_link_libraries(AntScript PUBLIC
  Ant::Core
  Ant::Reflection
  Ant::Scene
)

ant_configure_target(AntScript)
