add_library(AntScene STATIC
  Public/Actor.h
  Public/ActorComponent.h
  Public/ActorHandle.h
  Public/Level.h
  Public/SceneComponent.h
  Public/World.h
  Private/Actor.cpp
  Private/ActorComponent.cpp
  Private/Level.cpp
  Private/SceneComponent.cpp
  Private/World.cpp
)

add_library(Ant::Scene ALIAS AntScene)

target_include_directories(AntScene
  PUBLIC
    Public
  PRIVATE
    Private
)

target_link_libraries(AntScene PUBLIC
  Ant::Core
)

ant_configure_target(AntScene)
