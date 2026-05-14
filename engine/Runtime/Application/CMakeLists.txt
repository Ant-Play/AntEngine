set(ANT_APPLICATION_SOURCES
  include/Ant/Application/Application.h
  include/Ant/Application/ApplicationMessageHandler.h
  include/Ant/Application/EngineLoop.h
  include/Ant/Application/InputEvent.h
  include/Ant/Application/Window.h
  include/Ant/Application/WindowDesc.h
  src/Application.cpp
  src/EngineLoop.cpp
)

if(WIN32)
  list(APPEND ANT_APPLICATION_SOURCES
    src/Windows/WindowsApplication.cpp
    src/Windows/WindowsApplication.h
    src/Windows/WindowsWindow.cpp
    src/Windows/WindowsWindow.h
  )
endif()

add_library(AntApplication STATIC
  ${ANT_APPLICATION_SOURCES}
)

add_library(Ant::Application ALIAS AntApplication)

target_include_directories(AntApplication PUBLIC
  include
)

target_link_libraries(AntApplication PUBLIC
  Ant::Core
)

if(WIN32)
  target_compile_definitions(AntApplication PRIVATE
    NOMINMAX
    WIN32_LEAN_AND_MEAN
    UNICODE
    _UNICODE
  )

  target_link_libraries(AntApplication PRIVATE
    user32
  )
endif()

ant_configure_target(AntApplication)
