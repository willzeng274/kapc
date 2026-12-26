kapb_schema_library(stored_schema stored.kapb)

# Everything but the windows.
add_library(core STATIC node.cpp node_thread.cpp records.cpp settings.cpp shortcuts.cpp talks.cpp)
target_include_directories(core PUBLIC .)
target_link_libraries(core PUBLIC session PRIVATE stored_schema warnings)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
