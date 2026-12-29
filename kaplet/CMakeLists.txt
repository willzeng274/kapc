# Lets others use this computer, without any windows of its own.
add_library(
  kaplet_core STATIC conversation.cpp update.cpp updater.cpp
                     $<IF:$<BOOL:${WIN32}>,update_windows.cpp,update_posix.cpp>
)
target_compile_definitions(kaplet_core PUBLIC KAPC_VERSION="${KAPC_VERSION}")
target_include_directories(kaplet_core PUBLIC .)
target_link_libraries(kaplet_core PUBLIC core PRIVATE warnings)

add_executable(kaplet MACOSX_BUNDLE main.cpp)
if(APPLE)
  # An app of its own, because macOS asks for permissions with its name and icon.
  set(ICON "${CMAKE_SOURCE_DIR}/app/package/kapc.icns")
  target_sources(kaplet PRIVATE events_apple.mm itself_apple.cpp "${ICON}")
  set_source_files_properties("${ICON}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_target_properties(
    kaplet PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/package/Info.plist.in"
  )
  target_compile_options(kaplet PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
else()
  target_sources(kaplet PRIVATE events_qt.cpp itself_other.cpp)
endif()
target_link_libraries(kaplet PRIVATE kaplet_core SDL3::SDL3-static warnings)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
