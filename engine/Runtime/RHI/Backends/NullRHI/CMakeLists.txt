add_library(AntNullRHI STATIC
  Public/NullRHI.h
  Private/NullRHI.cpp
)

add_library(Ant::NullRHI ALIAS AntNullRHI)

target_include_directories(AntNullRHI
  PUBLIC
    Public
  PRIVATE
    Private
)

target_link_libraries(AntNullRHI PUBLIC
  Ant::RHI
)

ant_configure_target(AntNullRHI)
