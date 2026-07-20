add_library(AntScene STATIC
  Public/Actor.h
  Public/ActorComponent.h
  Public/ActorHandle.h
  Public/CameraComponent.h
  Public/DirectionalLightComponent.h
  Public/Level.h
  Public/SceneLifecycle.h
  Public/SceneReflection.h
  Public/SceneComponent.h
  Public/StaticMeshComponent.h
  Public/World.h
  Private/Actor.cpp
  Private/ActorComponent.cpp
  Private/CameraComponent.cpp
  Private/DirectionalLightComponent.cpp
  Private/Level.cpp
  Private/SceneLifecycle.cpp
  Private/SceneReflection.cpp
  Private/SceneComponent.cpp
  Private/StaticMeshComponent.cpp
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
  Ant::Asset
  Ant::Core
  Ant::Reflection
)

ant_configure_target(AntScene)
