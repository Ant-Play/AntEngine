add_library(AntAsset STATIC
  Public/AssetData.h
  Public/AssetDependencyExtractor.h
  Public/AssetHandle.h
  Public/AssetId.h
  Public/AssetImporter.h
  Public/AssetManager.h
  Public/RenderAssetResolver.h
  Public/AssetMetadata.h
  Public/AssetPath.h
  Public/AssetReference.h
  Public/AssetReflection.h
  Public/AssetRegistry.h
  Public/AssetType.h
  Public/PreparedAssetAcquisition.h
  Public/PreparedAssetManagerRebind.h
  Public/PreparedAssetRegistryUpdate.h
  Public/AntMeshLoader.h
  Public/HeightfieldAsset.h
  Public/MaterialAsset.h
  Public/MeshSkin.h
  Public/SkinGITrace.h
  Public/StaticMeshAsset.h
  Public/TextureAsset.h
  Public/VirtualAsset.h
  Private/AssetId.cpp
  Private/AssetImporter.cpp
  Private/AssetManager.cpp
  Private/AssetMetadata.cpp
  Private/PreparedAssetAcquisition.cpp
  Private/PreparedAssetManagerRebind.cpp
  Private/PreparedAssetRegistryUpdate.cpp
  Private/AssetPath.cpp
  Private/AssetReference.cpp
  Private/AssetReflection.cpp
  Private/AssetRegistry.cpp
  Private/AssetType.cpp
  Private/AntMeshLoader.cpp
  Private/HeightfieldAsset.cpp
  Private/MaterialAsset.cpp
  Private/SkinGITrace.cpp
  Private/StaticMeshAsset.cpp
  Private/TextureAsset.cpp
  Private/VirtualAsset.cpp
  Private/VirtualGeometryCook.cpp
  Private/VirtualGeometryCook.h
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
