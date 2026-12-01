add_executable(AntImport src/Main.cpp)
target_link_libraries(AntImport PRIVATE Ant::ContentImport)
ant_configure_program(AntImport)
