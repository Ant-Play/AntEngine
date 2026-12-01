add_library(AntGameFramework STATIC
  Public/GameInstance.h
  Public/RuntimePackage.h
  Private/GameInstance.cpp
  Private/RuntimePackage.cpp
)

add_library(Ant::GameFramework ALIAS AntGameFramework)

target_include_directories(AntGameFramework PUBLIC Public)
target_link_libraries(AntGameFramework PUBLIC
  Ant::Asset
  Ant::Core
  Ant::Reflection
  Ant::Scene
  Ant::Script
  Ant::Serialization
)

ant_configure_target(AntGameFramework)
