add_library(AntContentImport STATIC
  Public/ContentImport.h
  Private/ImportInternals.h
  Private/ContentImport.cpp
  Private/GltfTranslation.cpp
  Private/PngTexture.cpp
)
add_library(Ant::ContentImport ALIAS AntContentImport)
target_include_directories(AntContentImport PUBLIC Public PRIVATE Private)
target_link_libraries(AntContentImport PUBLIC Ant::Asset PRIVATE Ant::Serialization)
if(WIN32)
  target_link_libraries(AntContentImport PRIVATE windowscodecs ole32)
endif()
ant_configure_target(AntContentImport)
