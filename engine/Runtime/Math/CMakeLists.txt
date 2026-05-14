add_library(AntMath STATIC
  include/Ant/Math/Vector.h
  src/Vector.cpp
)

add_library(Ant::Math ALIAS AntMath)

target_include_directories(AntMath PUBLIC
  include
)

target_link_libraries(AntMath PUBLIC
  Ant::Core
)

ant_configure_target(AntMath)
