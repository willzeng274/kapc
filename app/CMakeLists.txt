kapb_schema_library(stored_schema stored.kapb)

# Everything but the windows.
add_library(core STATIC node.cpp settings.cpp)
target_include_directories(core PUBLIC .)
target_link_libraries(core PUBLIC session PRIVATE stored_schema warnings)

include(Accesskit)
include(Imgui)
add_library(
  ui STATIC
  ui/accessibility.cpp
  ui/application.cpp
  ui/keyboard.cpp
  ui/main_page.cpp
  ui/scrolling.cpp
  ui/session_window.cpp
  ui/window.cpp
)
if(APPLE)
  target_sources(ui PRIVATE ui/texture_apple.cpp)
else()
  target_sources(ui PRIVATE ui/texture_ffmpeg.cpp)
endif()
target_link_libraries(ui PUBLIC core imgui PRIVATE warnings)
if(TARGET accesskit)
  target_link_libraries(ui PRIVATE accesskit)
endif()

# Its own identifier. It must stay the same, because macOS remembers by it what the
# program may do.
set(KAPC_IDENTIFIER dev.wzeng.kapc)
add_executable(kapc WIN32 MACOSX_BUNDLE ui/main.cpp)
target_compile_definitions(
  kapc PRIVATE KAPC_VERSION="${PROJECT_VERSION}" KAPC_IDENTIFIER="${KAPC_IDENTIFIER}"
)
target_link_libraries(kapc PRIVATE ui warnings)
if(APPLE)
  set(ICON "${CMAKE_CURRENT_SOURCE_DIR}/package/kapc.icns")
  target_sources(kapc PRIVATE "${ICON}")
  set_source_files_properties("${ICON}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
  set_target_properties(
    kapc PROPERTIES MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/package/Info.plist.in"
  )
  # Only a real one lets macOS remember, over updates, what the program may do.
  set(KAPC_SIGN_AS "-" CACHE STRING "A Developer ID in the keychain, or - for none")
  set(SIGN codesign --force --sign "${KAPC_SIGN_AS}")
  if(NOT KAPC_SIGN_AS STREQUAL "-")
    list(APPEND SIGN --options runtime --timestamp)
  endif()
  add_custom_command(
    TARGET kapc POST_BUILD
    COMMAND ${SIGN} --entitlements "${CMAKE_CURRENT_SOURCE_DIR}/package/entitlements.plist"
            "$<TARGET_BUNDLE_DIR:kapc>"
    VERBATIM
  )
elseif(WIN32)
  enable_language(RC)
  target_sources(kapc PRIVATE package/kapc.rc)
endif()

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
