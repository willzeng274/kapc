# https://ffmpeg.org, GPL 3 in these builds. From the system on Linux. On Windows only the parts that
# kapc needs, linked as DLLs, as tools/ffmpeg-windows.Dockerfile makes them.
add_library(ffmpeg INTERFACE)
if(WIN32)
  include(FetchContent)
  FetchContent_Declare(
    ffmpeg_build
    URL https://github.com/willzeng274/kapc/releases/download/ffmpeg-9.1/ffmpeg-9.1-kapc-windows-x64.zip
    URL_HASH SHA256=f1d268f92d50958e0fb0c672e561271e962c2c6716fb1f695e1a3a919d2a580a
  )
  FetchContent_MakeAvailable(ffmpeg_build)
  target_include_directories(ffmpeg SYSTEM INTERFACE "${ffmpeg_build_SOURCE_DIR}/include")
  foreach(LIBRARY avcodec avdevice avformat avutil swscale)
    target_link_libraries(ffmpeg INTERFACE "${ffmpeg_build_SOURCE_DIR}/lib/lib${LIBRARY}.dll.a")
  endforeach()
  # Programs only start with the DLLs next to them.
  set(FFMPEG_DLLS "${ffmpeg_build_SOURCE_DIR}/bin" CACHE INTERNAL "")
  file(COPY "${FFMPEG_DLLS}/" DESTINATION "${CMAKE_RUNTIME_OUTPUT_DIRECTORY}"
       FILES_MATCHING PATTERN "*.dll")
else()
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(FFMPEG_LIBRARIES REQUIRED IMPORTED_TARGET libavcodec libavdevice
                    libavformat libavutil libswscale)
  target_link_libraries(ffmpeg INTERFACE PkgConfig::FFMPEG_LIBRARIES)
endif()
