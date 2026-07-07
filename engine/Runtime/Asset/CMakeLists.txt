add_library(AntAsset STATIC
  Public/AntMeshLoader.h
  Public/MaterialAsset.h
  Public/StaticMeshAsset.h
  Public/TextureAsset.h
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
)

ant_configure_target(AntAsset)
