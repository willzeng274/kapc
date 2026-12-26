# https://ffmpeg.org, GPL 3 in these builds. From the system on Linux, and a ready
# build on Windows, where it is linked as a DLL.
add_library(ffmpeg INTERFACE)
if(WIN32)
  include(FetchContent)
  FetchContent_Declare(
    ffmpeg_build
    URL https://github.com/GyanD/codexffmpeg/releases/download/9.1/ffmpeg-9.1-full_build-shared.7z
    URL_HASH SHA256=6bc6f09cd4379ed914489728044c1e0115861a9d47f7a1c07d71b8bec02708d7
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
