set(SOURCES receiver.cpp sender.cpp)
if(APPLE)
  add_library(video STATIC codec_apple.mm picture_apple.mm screen_apple.mm ${SOURCES})
  target_compile_options(video PRIVATE -fobjc-arc)
  target_link_libraries(
    video PUBLIC "-framework AppKit" "-framework CoreMedia" "-framework CoreVideo"
                 "-framework ScreenCaptureKit" "-framework VideoToolbox"
  )
else()
  include(Ffmpeg)
  add_library(video STATIC codec_ffmpeg.cpp picture_ffmpeg.cpp screen_ffmpeg.cpp ${SOURCES})
  target_link_libraries(video PUBLIC ffmpeg)
  if(NOT WIN32)
    find_package(X11 REQUIRED COMPONENTS Xrandr)
    target_link_libraries(video PRIVATE X11::Xrandr)
  endif()
endif()
target_include_directories(video PUBLIC include)
target_link_libraries(video PRIVATE warnings)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

if(KAPC_BENCHMARKS)
  add_subdirectory(bench)
endif()
