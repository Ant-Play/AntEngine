add_library(AntSerialization STATIC
  Public/AssetDocument.h
  Public/MaterialGraph.h
  Private/MaterialGraph.cpp
  Public/AssetSerializer.h
  Public/LegacySceneObjectId.h
  Public/LegacySceneDocument.h
  Public/PrefabDocument.h
  Public/PrefabInstance.h
  Public/SceneDocument.h
  Public/SceneAssetServices.h
  Public/SceneMigrationContext.h
  Public/SceneSerializer.h
  Public/SerializationDiagnostics.h
  Public/SerializationResult.h
  Private/AssetSerializer.cpp
  Private/PrefabDocument.cpp
  Private/SceneAssetServices.cpp
  Private/SceneSerializer.cpp
  Private/SceneV2Serializer.cpp
)

add_library(Ant::Serialization ALIAS AntSerialization)

target_include_directories(AntSerialization
  PUBLIC
    Public
  PRIVATE
    Private
)

target_link_libraries(AntSerialization PUBLIC
  Ant::Asset
  Ant::Core
  Ant::Reflection
  Ant::Scene
)

ant_configure_target(AntSerialization)
