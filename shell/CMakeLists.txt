# Runs commands for whoever is signed in.
find_package(Threads REQUIRED)
if(WIN32)
  add_library(shell STATIC command_windows.cpp)
else()
  add_library(shell STATIC command_posix.cpp)
endif()
target_include_directories(shell PUBLIC include PRIVATE .)
target_link_libraries(shell PRIVATE Threads::Threads warnings)

if(APPLE)
  add_executable(kapc-commands MACOSX_BUNDLE commands_apple.cpp)
  set(ICON "${CMAKE_SOURCE_DIR}/app/package/kapc.icns")
  target_sources(kapc-commands PRIVATE "${ICON}")
  set_source_files_properties("${ICON}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_target_properties(
    kapc-commands
    PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/package/Info.plist.in"
  )
  target_link_libraries(kapc-commands PRIVATE warnings)
endif()

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
