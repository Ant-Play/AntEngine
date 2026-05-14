add_library(AntCore STATIC
  include/Ant/Core/Version.h
  src/Version.cpp
)

add_library(Ant::Core ALIAS AntCore)

target_include_directories(AntCore PUBLIC
  include
)

ant_configure_target(AntCore)
