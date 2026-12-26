include(Opus)
include(Sdl)

add_library(sound STATIC devices_sdl.cpp encoder.cpp player.cpp)
if(APPLE)
  target_sources(sound PRIVATE system_apple.mm voice_apple.cpp)
  set_source_files_properties(system_apple.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
  target_link_libraries(
    sound PUBLIC "-framework AudioToolbox" "-framework CoreMedia" "-framework Foundation" "-framework ScreenCaptureKit"
  )
  add_subdirectory(driver)
else()
  target_sources(sound PRIVATE system_sdl.cpp)
endif()
target_include_directories(sound PUBLIC include)
target_link_libraries(sound PRIVATE Opus::opus SDL3::SDL3-static warnings)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()
