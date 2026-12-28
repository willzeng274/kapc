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
    pkg_check_modules(PIPEWIRE REQUIRED IMPORTED_TARGET libpipewire-0.3)
    target_sources(video PRIVATE capture_pipewire.cpp)
    target_link_libraries(video PRIVATE PkgConfig::PIPEWIRE X11::Xrandr desktop)
  endif()
endif()
target_include_directories(video PUBLIC include)
target_link_libraries(video PRIVATE journal warnings)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

if(KAPC_BENCHMARKS)
  add_subdirectory(bench)
endif()
