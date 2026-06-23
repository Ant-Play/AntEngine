add_library(AntAsset STATIC
  Public/AntMeshLoader.h
  Public/StaticMeshAsset.h
  Private/AntMeshLoader.cpp
  Private/StaticMeshAsset.cpp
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
