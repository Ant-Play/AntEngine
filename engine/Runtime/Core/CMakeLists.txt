add_library(AntCore STATIC
  include/Ant/Core/Assert.h
  include/Ant/Core/Log.h
  include/Ant/Core/LogCategory.h
  include/Ant/Core/LogSink.h
  include/Ant/Core/LogVerbosity.h
  include/Ant/Core/Version.h
  src/Assert.cpp
  src/Log.cpp
  src/Version.cpp
)

add_library(Ant::Core ALIAS AntCore)

target_include_directories(AntCore PUBLIC
  include
)

ant_configure_target(AntCore)
