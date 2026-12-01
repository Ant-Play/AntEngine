add_library(AntGameFramework STATIC
  Public/GameInstance.h
  Public/GameplayActions.h
  Public/GameplayClock.h
  Public/GameplayQueries.h
  Public/GameplaySession.h
  Private/GameInstanceGameplay.cpp
  Private/GameplayActions.cpp
  Private/GameplayData.h
  Private/GameplayData.cpp
  Private/GameplayQueries.cpp
  Private/GameplaySession.cpp
  Public/RuntimePackage.h
  Public/PackageAssetStream.h
  Private/PackageAssetStream.cpp
  Private/GameInstance.cpp
  Private/RuntimePackage.cpp
)

add_library(Ant::GameFramework ALIAS AntGameFramework)

target_include_directories(AntGameFramework PUBLIC Public)
target_link_libraries(AntGameFramework PUBLIC
  Ant::Application
  Ant::Asset
  Ant::Core
  Ant::GeometryCore
  Ant::Reflection
  Ant::Scene
  Ant::Script
  Ant::Serialization
)

ant_configure_target(AntGameFramework)
