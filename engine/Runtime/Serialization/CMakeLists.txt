add_library(AntSerialization STATIC
  Public/AssetDocument.h
  Public/AssetSerializer.h
  Public/SceneDocument.h
  Public/SceneObjectId.h
  Public/SceneSerializer.h
  Public/SerializationDiagnostics.h
  Public/SerializationResult.h
  Private/AssetSerializer.cpp
  Private/SceneSerializer.cpp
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
