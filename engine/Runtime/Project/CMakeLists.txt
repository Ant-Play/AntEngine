add_library(AntProject STATIC
  Public/ProjectContext.h
  Public/ProjectDescriptor.h
  Public/ProjectPaths.h
  Private/ProjectContext.cpp
  Private/ProjectDescriptor.cpp
  Private/ProjectPaths.cpp
)

add_library(Ant::Project ALIAS AntProject)

target_include_directories(AntProject
  PUBLIC
    Public
  PRIVATE
    Private
)

target_link_libraries(AntProject PUBLIC
  Ant::Asset
  Ant::Core
)

ant_configure_target(AntProject)
