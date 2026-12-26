if(APPLE)
  add_library(video STATIC codec_apple.mm picture_apple.mm)
  target_compile_options(video PRIVATE -fobjc-arc)
  target_link_libraries(
    video PUBLIC "-framework CoreMedia" "-framework CoreVideo" "-framework Foundation"
                 "-framework VideoToolbox"
  )
else()
  include(Ffmpeg)
  add_library(video STATIC codec_ffmpeg.cpp picture_ffmpeg.cpp)
  target_link_libraries(video PUBLIC ffmpeg)
endif()
target_include_directories(video PUBLIC include)
target_link_libraries(video PRIVATE warnings)

if(BUILD_TESTING)
  add_subdirectory(tests)
endif()

if(KAPC_BENCHMARKS)
  add_subdirectory(bench)
endif()
