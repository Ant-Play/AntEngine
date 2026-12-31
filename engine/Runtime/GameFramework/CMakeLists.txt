add_library(AntGameFramework STATIC
  Public/GameInstance.h
  Public/GameplayActions.h
  Public/GameInterface.h
  Private/GameInterface.cpp
  Public/GameplayClock.h
  Public/SceneSimulation.h
  Private/SceneSimulation.cpp
  Public/GameplayQueries.h
  Public/GameplaySession.h
  Public/LegacyGameplayBindings.h
  Private/GameInstanceGameplay.cpp
  Private/GameplayActions.cpp
  Private/GameplayData.h
  Private/GameplayData.cpp
  Private/MotionBinding.cpp
  Private/GameplayPhysics.cpp
  Private/GameplayPhysics.h
  Private/GameplayPrefabAssets.cpp
  Private/GameplayQueries.cpp
  Private/HeightfieldQueries.cpp
  Private/HeightfieldQueries.h
  Private/LegacyGameplayBindings.cpp
  Private/GameplaySession.cpp
  Public/RuntimePackage.h
  Public/PackageAssetStream.h
  Private/PackageAssetStream.cpp
  Private/GameInstance.cpp
  Private/GameInstanceRegions.cpp
  Private/RuntimePackage.cpp
)

add_library(Ant::GameFramework ALIAS AntGameFramework)

target_include_directories(AntGameFramework PUBLIC Public)
target_link_libraries(AntGameFramework PUBLIC
  Ant::Application
  Ant::Asset
  Ant::Core
  Ant::GeometryCore
  Ant::Physics
  Ant::Reflection
  Ant::Scene
  Ant::Script
  Ant::Serialization
)

ant_configure_target(AntGameFramework)
if(MSVC)
  target_compile_options(AntGameFramework PRIVATE /utf-8)
endif()
