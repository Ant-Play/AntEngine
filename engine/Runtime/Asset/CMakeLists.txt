add_library(AntAsset STATIC
  Public/AssetReference.h
  Public/AssetReflection.h
  Public/AntMeshLoader.h
  Public/MaterialAsset.h
  Public/StaticMeshAsset.h
  Public/TextureAsset.h
  Private/AssetReference.cpp
  Private/AssetReflection.cpp
  Private/AntMeshLoader.cpp
  Private/MaterialAsset.cpp
  Private/StaticMeshAsset.cpp
  Private/TextureAsset.cpp
)

add_library(Ant::Asset ALIAS AntAsset)

target_include_directories(AntAsset
  PUBLIC
    Public
  PRIVATE
    Private
)

target_link_libraries(AntAsset PUBLIC
  Ant::Core
  Ant::Reflection
)

ant_configure_target(AntAsset)
