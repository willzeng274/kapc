# Runs commands for whoever is signed in.
find_package(Threads REQUIRED)
if(WIN32)
  add_library(shell STATIC command_windows.cpp)
else()
  add_library(shell STATIC command_posix.cpp)
endif()
target_include_directories(shell PUBLIC include PRIVATE .)
target_link_libraries(shell PRIVATE Threads::Threads warnings)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
