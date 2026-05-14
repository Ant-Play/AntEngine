add_library(AntApplication STATIC
  include/Ant/Application/Application.h
  include/Ant/Application/ApplicationMessageHandler.h
  include/Ant/Application/InputEvent.h
  include/Ant/Application/Window.h
  include/Ant/Application/WindowDesc.h
  src/Application.cpp
)

add_library(Ant::Application ALIAS AntApplication)

target_include_directories(AntApplication PUBLIC
  include
)

target_link_libraries(AntApplication PUBLIC
  Ant::Core
)

ant_configure_target(AntApplication)
