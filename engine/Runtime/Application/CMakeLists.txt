set(ANT_APPLICATION_SOURCES
  Public/Application.h
  Public/ApplicationMessageHandler.h
  Public/CloseRequest.h
  Public/EngineLoop.h
  Public/InputEvent.h
  Public/Window.h
  Public/WindowDesc.h
  Private/Application.cpp
  Private/EngineLoop.cpp
)

if(WIN32)
  list(APPEND ANT_APPLICATION_SOURCES
    Private/Windows/WindowsApplication.cpp
    Private/Windows/WindowsApplication.h
    Private/Windows/WindowsWindow.cpp
    Private/Windows/WindowsWindow.h
  )
endif()

add_library(AntApplication STATIC
  ${ANT_APPLICATION_SOURCES}
)

add_library(Ant::Application ALIAS AntApplication)

target_include_directories(AntApplication
  PUBLIC
    Public
  PRIVATE
    Private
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
