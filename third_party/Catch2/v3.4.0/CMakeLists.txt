add_library(AntCatch2 STATIC
  extras/catch_amalgamated.cpp
  extras/catch_amalgamated.hpp
)

add_library(Ant::Catch2 ALIAS AntCatch2)

target_include_directories(AntCatch2 PUBLIC
  extras
)

ant_configure_target(AntCatch2)
