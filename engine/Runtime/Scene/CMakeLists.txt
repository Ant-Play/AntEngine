add_library(AntScene STATIC
  Public/Actor.h
  Public/ActorTypeCatalog.h
  Public/ActorComponent.h
  Public/ActorHandle.h
  Public/BoxColliderComponent.h
  Public/FoliageComponent.h
  Private/FoliagePropertyAccess.h
  Public/RigidBodyComponent.h
  Private/RigidBodyPropertyAccess.h
  Public/CameraComponent.h
  Public/DirectionalLightComponent.h
  Public/HeightfieldColliderComponent.h
  Public/LightingSettings.h
  Public/SkyLightComponent.h
  Public/PointLightComponent.h
  Public/SpotLightComponent.h
  Private/LightingPropertyAccess.h
  Public/Level.h
  Public/PreparedWorldReplacement.h
  Public/SceneLifecycle.h
  Public/SceneObjectRegistry.h
  Public/SceneReflection.h
  Public/SceneComponent.h
  Public/StaticMeshComponent.h
  Public/World.h
  Public/WorldChangeJournal.h
  Public/WorldAuthoringSnapshot.h
  Public/WorldMutationBatch.h
  Private/Actor.cpp
  Private/ActorTypeCatalog.cpp
  Private/ActorComponent.cpp
  Private/BoxColliderComponent.cpp
  Private/BoxColliderPropertyAccess.h
  Private/CameraComponent.cpp
  Private/DirectionalLightComponent.cpp
  Private/HeightfieldColliderComponent.cpp
  Private/DetachedSceneObjectValidator.h
  Private/Level.cpp
  Private/PreparedWorldReplacement.cpp
  Private/PreparedSceneObjectReferenceAccessBridge.h
  Private/ReflectedSceneObjectTypeAccess.h
  Private/ReflectedWorldMutationReferenceSource.cpp
  Private/SceneLifecycle.cpp
  Private/SceneObjectRegistry.cpp
  Private/SceneReflection.cpp
  Private/SceneComponent.cpp
  Private/StaticMeshComponent.cpp
  Private/TestSupport/PreparedWorldReplacementTestAccess.h
  Private/TestSupport/WorldAuthoringSnapshotTestAccess.h
  Private/TestSupport/WorldMutationBatchTestAccess.h
  Private/World.cpp
  Private/WorldAuthoringSnapshot.cpp
  Private/WorldMutationBatch.cpp
  Private/WorldMutationExternalPublicationAuthorization.h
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
